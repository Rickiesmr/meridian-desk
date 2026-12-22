// 远程时暂停 Mac 的隔空投送接口（R-045，T-R045-2）：什么时候算“正在远程”、开关关着时不动、退出前一定还回去。
package node

import (
	"context"
	"errors"
	"io"
	"log/slog"
	"path/filepath"
	"sync"
	"testing"
	"time"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/clock"
	"meridiandesk/svc/config"
	"meridiandesk/svc/guard"
	"meridiandesk/svc/pairing"
	"meridiandesk/svc/protocol/ipcpb"
)

// airdropCalls 记下 Options.PauseAirDrop 收到的值，只记变化。
type airdropCalls struct {
	mu   sync.Mutex
	last bool
	seen []bool
	fail error
}

func (a *airdropCalls) set(on bool) error {
	a.mu.Lock()
	defer a.mu.Unlock()
	if on != a.last {
		a.last, a.seen = on, append(a.seen, on)
	}
	return a.fail
}

func (a *airdropCalls) paused() bool {
	a.mu.Lock()
	defer a.mu.Unlock()
	return a.last
}

func airdropNode(t *testing.T, a *airdropCalls) (n *Node, stop func()) {
	t.Helper()
	n = &Node{o: Options{PauseAirDrop: a.set, Log: slog.New(slog.NewTextHandler(io.Discard, nil))},
		settings: config.Settings{PauseAirDrop: true}, outgoing: map[string]*outgoing{}, sessionPoke: make(chan struct{}, 1),
		adm: admission.New(admission.Options{AllowControl: true, NewToken: newToken})}
	ctx, cancel := context.WithCancel(context.Background())
	done := make(chan struct{})
	go func() { defer close(done); n.watchAirDrop(ctx) }()
	stop = func() { cancel(); <-done }
	t.Cleanup(stop)
	return n, stop
}

func eventually(t *testing.T, what string, ok func() bool) {
	t.Helper()
	for end := time.Now().Add(2 * time.Second); time.Now().Before(end); time.Sleep(time.Millisecond) {
		if ok() {
			return
		}
	}
	t.Fatal("等不到：" + what)
}

func TestAirDropPausedWhileControlling(t *testing.T) {
	a := &airdropCalls{}
	n, _ := airdropNode(t, a)
	o := &outgoing{done: make(chan struct{})}
	n.mu.Lock()
	n.outgoing["r1"] = o
	n.mu.Unlock()
	n.sessionsChanged()
	time.Sleep(20 * time.Millisecond)
	if a.paused() {
		t.Fatal("对方还没放行，没有画面，不该暂停隔空投送")
	}
	(&follower{n: n, o: o}).setGranted(true)
	eventually(t, "放行后暂停", a.paused)
	n.dropOutgoing("r1", o)
	eventually(t, "断开后恢复", func() bool { return !a.paused() })
	select {
	case <-o.done:
	default:
		t.Fatal("会话结束要告诉同一台电脑上第二次点连接的那条流")
	}
}

func TestAirDropFollowsSwitch(t *testing.T) {
	a := &airdropCalls{}
	n, _ := airdropNode(t, a)
	n.mu.Lock()
	n.settings.PauseAirDrop = false
	n.outgoing["r1"] = &outgoing{granted: true, done: make(chan struct{})}
	n.mu.Unlock()
	n.sessionsChanged()
	time.Sleep(20 * time.Millisecond)
	if a.paused() {
		t.Fatal("开关关着时不动隔空投送")
	}
	n.mu.Lock()
	n.settings.PauseAirDrop = true
	n.mu.Unlock()
	n.sessionsChanged()
	eventually(t, "远程中打开开关，马上生效", a.paused)
}

func TestAirDropRestoredBeforeServiceExits(t *testing.T) {
	a := &airdropCalls{}
	n, stop := airdropNode(t, a)
	n.mu.Lock()
	n.outgoing["r1"] = &outgoing{granted: true, done: make(chan struct{})}
	n.mu.Unlock()
	n.sessionsChanged()
	eventually(t, "远程中暂停", a.paused)
	stop() // 组网服务在远程中退出（升级、菜单栏退出）
	if a.paused() {
		t.Fatal("退出前要还回去，不然隔空投送一直用不了")
	}
}

func TestAirDropFailureDoesNotStopTheService(t *testing.T) {
	a := &airdropCalls{fail: errors.New("系统不让关")}
	n, _ := airdropNode(t, a)
	o := &outgoing{done: make(chan struct{})}
	n.mu.Lock()
	n.outgoing["r1"] = o
	n.mu.Unlock()
	(&follower{n: n, o: o}).setGranted(true)
	eventually(t, "试过暂停", a.paused)
	n.dropOutgoing("r1", o)
	eventually(t, "出错以后照样跟着会话走", func() bool { return !a.paused() })
}

// 设置页拨开关：存盘、读回来一样，正在远程时马上生效，不用断开重连。
func TestAirDropSwitchFromSettingsPage(t *testing.T) {
	a := &airdropCalls{}
	n, _ := airdropNode(t, a)
	var saved config.Settings
	n.o.SaveSettings = func(s config.Settings) error { saved = s; return nil }
	n.o.Clock, n.o.Net = clock.NewFake(listT0), &stubNet{}
	phones, err := pairing.LoadPhones(filepath.Join(t.TempDir(), "trust.json"))
	if err != nil {
		t.Fatal(err)
	}
	n.phones = phones
	n.guard = guard.New(quietSystem{})
	n.mu.Lock()
	n.outgoing["r1"] = &outgoing{granted: true, done: make(chan struct{})}
	n.mu.Unlock()
	n.sessionsChanged()
	eventually(t, "远程中暂停", a.paused)
	s := &ipcServer{n: n}
	cur, err := s.GetSettings(context.Background(), &ipcpb.Empty{})
	if err != nil || !cur.PauseAirdrop {
		t.Fatalf("设置页应读到开着：%v %v", cur, err)
	}
	cur.PauseAirdrop = false
	if r, err := s.UpdateSettings(context.Background(), cur); err != nil || r.Code != "" {
		t.Fatalf("关掉开关：%v %v", r, err)
	}
	eventually(t, "关掉后马上恢复隔空投送", func() bool { return !a.paused() })
	if saved.PauseAirDrop {
		t.Fatal("关掉的开关要存盘")
	}
}

// Windows 没有这个挂钩：协程直接退出，不占着。
func TestAirDropNotNeededOnWindows(t *testing.T) {
	n := &Node{}
	done := make(chan struct{})
	go func() { n.watchAirDrop(context.Background()); close(done) }()
	select {
	case <-done:
	case <-time.After(2 * time.Second):
		t.Fatal("没有挂钩时应直接返回")
	}
}
