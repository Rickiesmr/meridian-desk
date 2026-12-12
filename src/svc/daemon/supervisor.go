// 守护的执行部分（R-009，K-07）：拉起推流进程、等它退出、按 Policy 决定多久后再拉起，远程重启时清零重来。
// 怎么拉起进程（Win 以 SYSTEM 进控制台会话、Mac 经 launchctl 起用户 LaunchAgent、测试构建起占位进程）由 Launcher 决定，
// 这里只管时间和状态；时间都取自 clock.Clock，验收测试用假时钟推进。

package daemon

import (
	"log/slog"
	"sync"
	"time"

	"meridiandesk/svc/clock"
)

// Process 是拉起来的推流进程。
type Process interface {
	// Wait 等进程退出。
	Wait() error
	// Kill 立刻结束进程（远程重启时用）。
	Kill() error
	// PID 是进程号，只用来写日志和给测试找进程。
	PID() int
}

// Launcher 拉起一次推流进程。返回错误等同于刚拉起就退出（算一次失败）。
type Launcher func() (Process, error)

// Phase 是对外报的推流进程状态。
type Phase int

const (
	// Held 表示暂停守护：还没开始，或 Mac 屏幕前没人登录（推流进程是用户 LaunchAgent，没人登录时拉不起来，
	// 不该算失败；R-011 的“等待本机登录”）。
	Held Phase = iota
	// Starting 表示刚退出、等 RestartDelay 后再拉起。
	Starting
	// Up 表示进程在跑。
	Up
	// Down 表示 5 分钟内失败 3 次，已停止自动重启（“推流服务异常”）。
	Down
)

// Supervisor 守护一个推流进程。零值不可用，用 NewSupervisor。
type Supervisor struct {
	clock    clock.Clock
	launch   Launcher
	log      *slog.Logger
	onChange func()

	mu     sync.Mutex
	policy *Policy
	proc   Process
	phase  Phase
	gen    int // 每拉起一次或远程重启一次加一：旧进程的退出、旧的重启计时到点时据此作废
}

// NewSupervisor 返回守护；onChange 在状态变了之后调用（不持锁），用来把新状态推给别的电脑。
func NewSupervisor(c clock.Clock, launch Launcher, log *slog.Logger, onChange func()) *Supervisor {
	if onChange == nil {
		onChange = func() {}
	}
	return &Supervisor{clock: c, launch: launch, log: log, onChange: onChange, policy: NewPolicy(c.Now())}
}

// Resume 开始（或恢复）守护：暂停中时清零失败计数、马上拉起；已在守护时什么都不做。
func (s *Supervisor) Resume() {
	s.mu.Lock()
	if s.phase != Held {
		s.mu.Unlock()
		return
	}
	s.policy = NewPolicy(s.clock.Now())
	s.startLocked()
	s.mu.Unlock()
	s.onChange()
}

// Hold 暂停守护：结束在跑的进程（如果有），作废等着的重启，之后不再拉起，直到 Resume。
func (s *Supervisor) Hold() {
	s.mu.Lock()
	if s.phase == Held {
		s.mu.Unlock()
		return
	}
	s.gen++
	if old := s.proc; old != nil {
		s.proc = nil
		_ = old.Kill()
	}
	s.phase = Held
	s.log.Info("暂停守护推流进程")
	s.mu.Unlock()
	s.onChange()
}

// Phase 返回当前状态。
func (s *Supervisor) Phase() Phase {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.phase
}

// PID 返回在跑的推流进程号；没在跑时为 0。
func (s *Supervisor) PID() int {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.phase != Up || s.proc == nil {
		return 0
	}
	return s.proc.PID()
}

// RemoteRestart 是本机主人在控制端点了“远程重启服务”：结束在跑的进程（如果有）、清零失败计数、马上重新拉起（R-009）。
// 不管当前是否异常都照做：主人觉得画面不对时也能用它重启推流（spec.md R-009 补充说明：只重启推流进程）。
func (s *Supervisor) RemoteRestart() {
	s.mu.Lock()
	if s.phase == Held { // 没人登录的 Mac：拉不起来，状态本来就是“等待本机登录”
		s.mu.Unlock()
		return
	}
	s.policy.OnRemoteRestart()
	if old := s.proc; old != nil {
		s.proc = nil
		if err := old.Kill(); err != nil {
			s.log.Warn("远程重启时结束旧推流进程失败", "pid", old.PID(), "err", err)
		}
	}
	s.log.Info("远程重启推流进程")
	s.startLocked()
	s.mu.Unlock()
	s.onChange()
}

// startLocked 拉起一次。调用方持有 mu。拉不起来按“刚拉起就退出”交给 Policy。
func (s *Supervisor) startLocked() {
	s.gen++
	gen := s.gen
	now := s.clock.Now()
	s.policy.OnStarted(now)
	p, err := s.launch()
	if err != nil {
		s.log.Warn("拉起推流进程失败", "err", err)
		s.exitedLocked(now)
		return
	}
	s.proc, s.phase = p, Up
	s.log.Info("推流进程已拉起", "pid", p.PID())
	go func() {
		err := p.Wait()
		s.mu.Lock()
		if s.gen != gen { // 远程重启时结束的旧进程：新进程已经接手，不算失败
			s.mu.Unlock()
			return
		}
		s.log.Warn("推流进程退出", "pid", p.PID(), "err", err)
		s.proc = nil
		s.exitedLocked(s.clock.Now())
		s.mu.Unlock()
		s.onChange()
	}()
}

// exitedLocked 按 Policy 处理一次退出：要么 RestartDelay 后再拉起，要么标异常停下。调用方持有 mu。
func (s *Supervisor) exitedLocked(now time.Time) {
	d := s.policy.OnExit(now)
	if !d.Restart {
		s.phase = Down
		s.log.Error("推流进程 5 分钟内 3 次启动后很快退出，停止自动重启，等本机主人远程重启")
		return
	}
	s.phase = Starting
	gen := s.gen
	s.clock.At(now.Add(d.After), func() {
		s.mu.Lock()
		if s.gen != gen || s.phase != Starting {
			s.mu.Unlock()
			return
		}
		s.startLocked()
		s.mu.Unlock()
		s.onChange()
	})
}
