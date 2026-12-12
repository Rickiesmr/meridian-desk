// Mac 的 guard.System：/dev/console 看有没有人登录、ioreg 看是否锁屏、fdesetup 读 FileVault、pmset 读电源、
// caffeinate 防睡眠（R-011、R-012 例外、R-016），pf 锚点只让本人其他电脑连屏幕共享（R-010，K-08）。
package guard

import (
	"fmt"
	"os"
	"os/exec"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"time"
)

// macState 是轮询的那几项系统状态。
type macState struct {
	console Console
	power   bool
}

type darwinSystem struct {
	poll poller[macState]

	mu        sync.Mutex
	caffeine  *exec.Cmd
	done      chan struct{} // caffeine 退出时关闭
	fv        bool
	fvChecked time.Time
	fw        Firewall
	legacyFW  bool // 旧版本的锚点（com.apple/onedesk）已经清过
	fwOK      bool
	fwChecked time.Time
}

// NewSystem 返回本平台的系统实现（组网服务是 root LaunchDaemon）。
// 每秒轮询一次：解锁后提示条限 1 秒补出（R-012），补出计时从这里发现解锁算起。电源变化不急，借着同一个轮询读。
func NewSystem() System {
	s := &darwinSystem{}
	s.poll = poller[macState]{read: func() macState { return macState{console(), acPower()} }, interval: time.Second}
	return s
}

func (s *darwinSystem) Console() Console         { return console() }
func (s *darwinSystem) OnPower() bool            { return acPower() }
func (s *darwinSystem) Changed() <-chan struct{} { return s.poll.wait() }

func (*darwinSystem) Edition() string { return EditionMac }

// pfAnchor：系统自带的 /etc/pf.conf 里有 anchor "com.apple/*"，挂在它下面的子锚点会被求值，不用改 pf.conf
// （改 pf.conf 系统升级会还原）。
const pfAnchor = "com.apple/meridiandesk"

// legacyPFAnchor 是 0.1.33 及以前用的锚点名，只用来清旧规则。
const legacyPFAnchor = "com.apple/onedesk"

// Firewall：推流和设备间协议只在 utun 上监听组网地址，不用建规则（Mac 自带的应用防火墙按程序签名放行，默认关着）。
// 兜底远程桌面是系统的屏幕共享，它在所有网卡上听 5900：开兜底时用 pf 只放行本人其他电脑，其余一律挡掉（单向门 U-5）。
// 屏幕共享本身要用户在系统设置里打开（root 守护进程开不了），开兜底的确认提示里写了。关兜底时清空锚点，不动屏幕共享。
func (s *darwinSystem) Firewall(want Firewall) (bool, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if want.Equal(s.fw) && s.fwOK && time.Since(s.fwChecked) < firewallRecheck {
		return true, nil
	}
	s.fw, s.fwChecked, s.fwOK = want, time.Now(), false
	if !s.legacyFW {
		// 0.1.33 及以前挂在 com.apple/onedesk 下（specs/004 R-403）。pf 规则重启就没，但升级不重启时旧兜底规则还在，清掉；
		// 锚点里本来就空时 pfctl 也返回成功
		if out, err := exec.Command("pfctl", "-a", legacyPFAnchor, "-F", "all").CombinedOutput(); err != nil {
			return false, fmt.Errorf("pfctl 清旧锚点：%w（%s）", err, strings.TrimSpace(string(out)))
		}
		s.legacyFW = true
	}
	rules := PFRules(want)
	load := exec.Command("pfctl", "-a", pfAnchor, "-f", "-")
	load.Stdin = strings.NewReader(rules)
	if out, err := load.CombinedOutput(); err != nil {
		return false, fmt.Errorf("pfctl 装规则：%w（%s）", err, strings.TrimSpace(string(out)))
	}
	if rules != "" {
		// pf 默认关着（重启后也会关）；已经开着时 pfctl -e 会报错，所以先看状态
		info, _ := exec.Command("pfctl", "-s", "info").Output()
		if !strings.Contains(string(info), "Status: Enabled") {
			if out, err := exec.Command("pfctl", "-e").CombinedOutput(); err != nil {
				return false, fmt.Errorf("pfctl 打开 pf：%w（%s）", err, strings.TrimSpace(string(out)))
			}
		}
	}
	s.fwOK = true
	return true, nil
}

// console：/dev/console 的属主是当前登录到屏幕前的用户，登录窗口（含快速切换用户时）是 root（R-011“等待本机登录”）；
// 有人登录时再看 IORegistry 根节点的 IOConsoleUsers：在控制台上的那个用户带 CGSSessionScreenIsLocked 就是锁屏。
// root 守护进程拿不到 CGSessionCopyCurrentDictionary（要在用户的图形会话里），ioreg 读的是同一份数据。
func console() Console {
	fi, err := os.Stat("/dev/console")
	if err != nil {
		return ConsoleNoUser
	}
	if st, ok := fi.Sys().(*syscall.Stat_t); !ok || st.Uid == 0 {
		return ConsoleNoUser
	}
	out, err := exec.Command("/usr/sbin/ioreg", "-n", "Root", "-d1", "-a").Output()
	if err != nil {
		return ConsoleDesktop
	}
	if screenLocked(out) {
		return ConsoleLocked
	}
	return ConsoleDesktop
}

// acPower：pmset -g ps 第一行是 “Now drawing from 'AC Power'” 或 'Battery Power'；读不出来按接着电源算（同 Win）。
func acPower() bool {
	out, err := exec.Command("/usr/bin/pmset", "-g", "ps").Output()
	if err != nil {
		return true
	}
	return !strings.Contains(string(out), "'Battery Power'")
}

// FileVault 用 fdesetup isactive（开着时输出 true）。开关 FileVault 要重启，所以 10 分钟读一次就够。
func (s *darwinSystem) FileVault() bool {
	s.mu.Lock()
	defer s.mu.Unlock()
	if time.Since(s.fvChecked) > 10*time.Minute {
		out, _ := exec.Command("/usr/bin/fdesetup", "isactive").Output()
		s.fv, s.fvChecked = strings.TrimSpace(string(out)) == "true", time.Now()
	}
	return s.fv
}

// KeepAwake 起一个 caffeinate -s（只在接着电源时防系统睡眠，pmset -g assertions 能看到），放下时结束它。
// -w 跟着组网服务的进程：服务崩了它也跟着退，不会留下一个永远不让睡的声明。用 caffeinate 而不用 IOPMAssertion，省得为这一件事上 cgo。
func (s *darwinSystem) KeepAwake(on bool) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	running := false
	if s.done != nil {
		select {
		case <-s.done: // 被别人杀掉了：需要时重起
		default:
			running = true
		}
	}
	if on == running {
		return nil
	}
	if !on {
		err := s.caffeine.Process.Kill()
		<-s.done
		s.caffeine, s.done = nil, nil
		return err
	}
	cmd := exec.Command("/usr/bin/caffeinate", "-s", "-w", strconv.Itoa(os.Getpid()))
	if err := cmd.Start(); err != nil {
		return err
	}
	done := make(chan struct{})
	go func() { cmd.Wait(); close(done) }()
	s.caffeine, s.done = cmd, done
	return nil
}
