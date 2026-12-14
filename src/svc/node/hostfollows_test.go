// Mac 菜单栏「退出」后推流进程跟着停（Options.HostFollowsAgent；2026-12-14 用户：“拉到垃圾站直接停止服务直接卸载”）：
// 后台模式都退出 agentGoneGrace 后暂停守护，没到时间不停（崩溃重拉、服务刚启动），后台模式回来马上恢复。
package node

import (
	"io"
	"log/slog"
	"sync"
	"testing"
	"time"

	"meridiandesk/svc/clock"
	"meridiandesk/svc/config"
	"meridiandesk/svc/daemon"
	"meridiandesk/svc/guard"
)

// deskSys 是有人坐在桌面前的假系统（只有 Console 有用）。
type deskSys struct{}

func (deskSys) Console() guard.Console                { return guard.ConsoleDesktop }
func (deskSys) FileVault() bool                       { return false }
func (deskSys) OnPower() bool                         { return true }
func (deskSys) KeepAwake(bool) error                  { return nil }
func (deskSys) Edition() string                       { return guard.EditionMac }
func (deskSys) Firewall(guard.Firewall) (bool, error) { return true, nil }
func (deskSys) Changed() <-chan struct{}              { return make(chan struct{}) }

// runProc 是一直在跑、被 Kill 才退出的假推流进程。
type runProc struct {
	once sync.Once
	done chan struct{}
}

func (p *runProc) Wait() error { <-p.done; return nil }
func (p *runProc) Kill() error { p.once.Do(func() { close(p.done) }); return nil }
func (p *runProc) PID() int    { return 1 }

func TestHostFollowsAgent(t *testing.T) {
	t0 := time.Date(2026, 12, 14, 12, 0, 0, 0, time.UTC)
	clk := clock.NewFake(t0)
	log := slog.New(slog.NewTextHandler(io.Discard, nil))
	g := guard.New(deskSys{})
	if err := g.Apply(config.Settings{}, nil); err != nil {
		t.Fatal(err)
	}
	n := &Node{o: Options{OS: "mac", HostFollowsAgent: true, Clock: clk, Log: log}, guard: g, agentsGone: t0}
	n.host = daemon.NewSupervisor(clk, func() (daemon.Process, error) { return &runProc{done: make(chan struct{})}, nil }, log, func() {})
	phase := func() daemon.Phase { time.Sleep(20 * time.Millisecond); return n.host.Phase() }

	n.syncHost()
	if p := phase(); p != daemon.Up {
		t.Fatalf("服务刚启动、后台模式还没来：推流应在跑，实际 %v", p)
	}
	clk.Set(t0.Add(agentGoneGrace - time.Second))
	n.syncHost()
	if p := phase(); p != daemon.Up {
		t.Fatalf("没到 %v 就停了推流：%v", agentGoneGrace, p)
	}
	clk.Set(t0.Add(agentGoneGrace))
	n.syncHost()
	if p := phase(); p != daemon.Held {
		t.Fatalf("后台模式退出 %v 后推流应暂停，实际 %v", agentGoneGrace, p)
	}
	n.mu.Lock()
	n.agents = 1
	n.mu.Unlock()
	n.syncHost()
	if p := phase(); p != daemon.Up {
		t.Fatalf("后台模式回来后推流应恢复，实际 %v", p)
	}

	// Win（不设 HostFollowsAgent）：没有后台模式也照常守护
	w := &Node{o: Options{OS: "win", Clock: clk, Log: log}, guard: g, agentsGone: t0}
	w.host = daemon.NewSupervisor(clk, func() (daemon.Process, error) { return &runProc{done: make(chan struct{})}, nil }, log, func() {})
	w.syncHost()
	if time.Sleep(20 * time.Millisecond); w.host.Phase() != daemon.Up {
		t.Fatalf("Win 没有后台模式时推流被停了：%v", w.host.Phase())
	}
}
