// 守护执行部分的单元测试（R-009，K-07）：进程退出、按策略延迟再拉起、拉不起来算失败、远程重启作废旧进程。
// 重启决策的边界在 policy_test.go；这里只验 Supervisor 把决策、进程和时钟接对了。
package daemon

import (
	"errors"
	"io"
	"log/slog"
	"sync"
	"testing"
	"time"

	"meridiandesk/svc/clock"
)

// fakeProc 是假的推流进程：exit 后 Wait 返回。
type fakeProc struct {
	pid  int
	done chan struct{}
	once sync.Once
}

func (p *fakeProc) Wait() error { <-p.done; return nil }
func (p *fakeProc) Kill() error { p.exit(); return nil }
func (p *fakeProc) PID() int    { return p.pid }
func (p *fakeProc) exit()       { p.once.Do(func() { close(p.done) }) }

type rig struct {
	t       *testing.T
	clk     *clock.Fake
	s       *Supervisor
	mu      sync.Mutex
	procs   []*fakeProc
	fail    bool
	changes chan struct{}
}

func newRig(t *testing.T) *rig {
	r := &rig{t: t, clk: clock.NewFake(time.Date(2026, 12, 9, 10, 0, 0, 0, time.UTC)), changes: make(chan struct{}, 100)}
	r.s = NewSupervisor(r.clk, r.launch, slog.New(slog.NewTextHandler(io.Discard, nil)), func() { r.changes <- struct{}{} })
	r.s.Resume()
	<-r.changes
	return r
}

func (r *rig) launch() (Process, error) {
	r.mu.Lock()
	defer r.mu.Unlock()
	if r.fail {
		return nil, errors.New("找不到推流程序")
	}
	p := &fakeProc{pid: 100 + len(r.procs), done: make(chan struct{})}
	r.procs = append(r.procs, p)
	return p, nil
}

func (r *rig) last() *fakeProc {
	r.mu.Lock()
	defer r.mu.Unlock()
	return r.procs[len(r.procs)-1]
}

// crashAfter 让在跑的进程跑 d 后退出，等守护处理完这次退出。
func (r *rig) crashAfter(d time.Duration) {
	r.clk.Set(r.clk.Now().Add(d))
	r.last().exit()
	select {
	case <-r.changes:
	case <-time.After(5 * time.Second):
		r.t.Fatal("守护没处理进程退出")
	}
}

// advance 推进假时钟（到点的重启在这里同步执行），再清掉这期间的变化通知，crashAfter 等的只是那次退出的。
func (r *rig) advance(d time.Duration) {
	r.clk.Set(r.clk.Now().Add(d))
	for {
		select {
		case <-r.changes:
		default:
			return
		}
	}
}

func TestRestartAfterExitWithinTenSeconds(t *testing.T) {
	r := newRig(t)
	if r.s.Phase() != Up || r.s.PID() != 100 {
		t.Fatalf("启动后应在跑 pid 100，得到 %v %d", r.s.Phase(), r.s.PID())
	}
	r.crashAfter(time.Hour)
	if r.s.Phase() != Starting || r.s.PID() != 0 {
		t.Fatalf("退出后应等待重启，得到 %v %d", r.s.Phase(), r.s.PID())
	}
	r.advance(10 * time.Second)
	if r.s.Phase() != Up || r.s.PID() != 101 {
		t.Fatalf("R-009：10 秒内应重新拉起，得到 %v %d", r.s.Phase(), r.s.PID())
	}
}

func TestThreeQuickExitsStop(t *testing.T) {
	r := newRig(t)
	for i := 0; i < 2; i++ {
		r.crashAfter(29 * time.Second)
		r.advance(10 * time.Second)
	}
	r.crashAfter(29 * time.Second)
	r.advance(time.Minute)
	if r.s.Phase() != Down || len(r.procs) != 3 {
		t.Fatalf("第 3 次快速退出后应停止自动重启，得到 %v、拉起 %d 次", r.s.Phase(), len(r.procs))
	}
}

func TestLaunchFailureCountsAsFailure(t *testing.T) {
	r := newRig(t)
	r.mu.Lock()
	r.fail = true
	r.mu.Unlock()
	r.crashAfter(time.Hour) // 正常跑了一小时才退，不算失败；之后每次都拉不起来
	for i := 0; i < 3; i++ {
		r.advance(10 * time.Second)
	}
	if r.s.Phase() != Down {
		t.Fatalf("连续 3 次拉不起来应标异常，得到 %v", r.s.Phase())
	}
}

func TestRemoteRestartClearsAndIgnoresOldExit(t *testing.T) {
	r := newRig(t)
	for i := 0; i < 3; i++ {
		r.crashAfter(time.Second)
		r.advance(10 * time.Second)
	}
	if r.s.Phase() != Down {
		t.Fatalf("前提：应已异常，得到 %v", r.s.Phase())
	}
	r.s.RemoteRestart()
	<-r.changes
	if r.s.Phase() != Up || r.s.PID() != 103 {
		t.Fatalf("远程重启后应在跑 pid 103，得到 %v %d", r.s.Phase(), r.s.PID())
	}
	// 在跑的时候再远程重启：旧进程被结束，它的退出不算失败、也不触发再拉一个
	old := r.last()
	r.s.RemoteRestart()
	<-r.changes
	<-old.done
	time.Sleep(50 * time.Millisecond) // 让旧进程的 Wait 协程跑完
	r.advance(time.Minute)
	if r.s.Phase() != Up || r.s.PID() != 104 || len(r.procs) != 5 {
		t.Fatalf("旧进程被结束后不应再拉起，得到 %v pid %d、拉起 %d 次", r.s.Phase(), r.s.PID(), len(r.procs))
	}
	// 失败计数已清零：再快速失败 2 次仍会重启
	for i := 0; i < 2; i++ {
		r.crashAfter(time.Second)
		r.advance(10 * time.Second)
	}
	if r.s.Phase() != Up {
		t.Fatalf("远程重启清零后 2 次失败不该异常，得到 %v", r.s.Phase())
	}
}

func TestHoldStopsAndResumeStartsFresh(t *testing.T) {
	r := newRig(t)
	r.crashAfter(time.Second)
	r.crashAfterRestart(time.Second)
	r.s.Hold()
	<-r.changes
	r.advance(time.Minute)
	if r.s.Phase() != Held || r.s.PID() != 0 || len(r.procs) != 2 {
		t.Fatalf("暂停后不应再拉起，得到 %v pid %d、拉起 %d 次", r.s.Phase(), r.s.PID(), len(r.procs))
	}
	r.s.Resume()
	<-r.changes
	// 恢复时失败计数清零：再快速失败 2 次（加上暂停前的 2 次共 4 次）仍会重启
	r.crashAfter(time.Second)
	r.crashAfterRestart(time.Second)
	r.advance(10 * time.Second)
	if r.s.Phase() != Up {
		t.Fatalf("恢复后计数应清零，得到 %v", r.s.Phase())
	}
}

// crashAfterRestart 等重启（10 秒内）后再跑 d 退出。
func (r *rig) crashAfterRestart(d time.Duration) {
	r.advance(10 * time.Second)
	r.crashAfter(d)
}
