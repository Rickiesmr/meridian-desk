// Mac 的 guard.System：/dev/console 看有没有人登录、ioreg 看是否锁屏、fdesetup 读 FileVault、pmset 读电源、
// caffeinate 防睡眠（R-011、R-012 例外、R-016）。
package guard

import (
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

// Firewall：Mac 自带的应用防火墙默认关着，开着时也按程序签名放行；推流和设备间协议只在 utun 上监听组网地址，不用建规则。
func (*darwinSystem) Firewall(bool) (bool, error) { return true, nil }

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
