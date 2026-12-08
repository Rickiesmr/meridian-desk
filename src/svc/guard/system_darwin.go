// Mac 的 guard.System：/dev/console 看有没有人登录、fdesetup 读 FileVault、pmset 读电源、caffeinate 防睡眠（R-011、R-016）。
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

type darwinSystem struct {
	poll poller[[2]bool] // 控制台有人登录、接着电源

	mu        sync.Mutex
	caffeine  *exec.Cmd
	done      chan struct{} // caffeine 退出时关闭
	fv        bool
	fvChecked time.Time
}

// NewSystem 返回本平台的系统实现（组网服务是 root LaunchDaemon）。
func NewSystem() System {
	s := &darwinSystem{}
	s.poll = poller[[2]bool]{read: func() [2]bool { return [2]bool{consoleUser(), acPower()} }, interval: 5 * time.Second}
	return s
}

func (s *darwinSystem) ConsoleUser() bool        { return consoleUser() }
func (s *darwinSystem) OnPower() bool            { return acPower() }
func (s *darwinSystem) Changed() <-chan struct{} { return s.poll.wait() }

// Firewall：Mac 自带的应用防火墙默认关着，开着时也按程序签名放行；推流和设备间协议只在 utun 上监听组网地址，不用建规则。
func (*darwinSystem) Firewall(bool) (bool, error) { return true, nil }

// consoleUser：/dev/console 的属主是当前登录到屏幕前的用户，登录窗口时是 root（R-011“等待本机登录”）。
func consoleUser() bool {
	fi, err := os.Stat("/dev/console")
	if err != nil {
		return false
	}
	st, ok := fi.Sys().(*syscall.Stat_t)
	return ok && st.Uid != 0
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
