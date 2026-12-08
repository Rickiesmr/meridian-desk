// 提示条例外的单元测试（R-012、R-011，D-16；design.md「提示条判定规则」，第 4 步模型的锁屏 / 注销故障和修复 F5）。
// 也是 spec.md 测试计划里 K-05 的组件测试“例外结束后提示条 1 秒内补出则会话继续、3 秒没补出则结束（BANNER_FAILED）”。
package admission

import (
	"testing"
	"time"
)

func (r *rig) console(c Console) []Effect { return r.do(ConsoleChanged{Console: c, Now: r.now}) }

// ownerSession：本人在普通桌面上连上并开流。
func ownerSession(t *testing.T) *rig {
	r := open(t)
	r.session("a1", alice)
	return r
}

// Win 重启后停在登录界面也能被连（T-R011-1）：没人登录时画不出提示条，判定为例外，不等回报。
func TestLoginScreenAllowsWithoutBanner(t *testing.T) {
	r := newRig(t, Options{AllowControl: true, Console: ConsoleNoUser})
	es := r.req("a1", alice)
	find[ShowBanner](t, es) // 照样发：登录后新起的后台模式订阅时会收到
	g := find[Allowed](t, es).Grant
	if _, armed := r.timers[TimerBanner]; armed {
		t.Fatal("例外里不该等提示条回报")
	}
	if rep := r.launch("a1", g); !rep.Allowed {
		t.Fatalf("登录界面时带放行码开流被拒：%+v", rep)
	}
}

// 等提示条时锁屏：判定为例外，直接进会话中（状态图“等提示条 → 会话中：……或判定为例外”）。
func TestLockWhileWaitingBannerAllows(t *testing.T) {
	r := open(t)
	r.req("a1", alice)
	find[Allowed](t, r.console(ConsoleLocked))
	if r.m.Mode() != InSession {
		t.Fatalf("要进会话中，现在 %v", r.m.Mode())
	}
}

// 解锁后 1 秒内补出：会话继续。
func TestUnlockRestoredWithin1s(t *testing.T) {
	r := ownerSession(t)
	r.console(ConsoleLocked)
	es := r.console(ConsoleDesktop)
	if b := find[ShowBanner](t, es); b.ID != "a1" || b.Seq == 0 {
		t.Fatalf("解锁后要重发提示条：%+v", b)
	}
	if got := r.timers[TimerRestore].At.Sub(r.now); got != time.Second {
		t.Fatalf("解锁后补出时限应为 1 秒，实际 %v", got)
	}
	r.after(500 * time.Millisecond)
	none[Ended](t, r.shown("a1"))
	none[Ended](t, r.fire(TimerRestore))
	if r.m.Mode() != InSession {
		t.Fatalf("补出了要继续会话，现在 %v", r.m.Mode())
	}
}

// 解锁后 1 秒没补出：结束会话，踢掉推流（BANNER_FAILED）。
func TestUnlockNotRestoredEnds(t *testing.T) {
	r := ownerSession(t)
	r.console(ConsoleLocked)
	r.console(ConsoleDesktop)
	es := r.fire(TimerRestore)
	if e := find[Ended](t, es); e.Code != "BANNER_FAILED" {
		t.Fatalf("没补出要以 BANNER_FAILED 结束：%+v", e)
	}
	find[Kick](t, es)
}

// 从登录界面刚登录：限 3 秒（后台模式要先启动，D-16），到点没补出就结束。
func TestLoginRestoreLimit3s(t *testing.T) {
	r := newRig(t, Options{AllowControl: true, Console: ConsoleNoUser})
	g := find[Allowed](t, r.req("a1", alice)).Grant
	r.launch("a1", g)
	r.do(AgentLost{Now: r.now}) // 登录界面本来就没有后台模式：例外里不算提示条失败
	r.after(time.Minute)
	es := r.console(ConsoleDesktop)
	find[ShowBanner](t, es)
	if got := r.timers[TimerRestore].At.Sub(r.now); got != 3*time.Second {
		t.Fatalf("刚登录的补出时限应为 3 秒，实际 %v", got)
	}
	if e := find[Ended](t, r.fire(TimerRestore)); e.Code != "BANNER_FAILED" {
		t.Fatalf("3 秒没补出要以 BANNER_FAILED 结束：%+v", e)
	}
}

// F5：锁屏期间那次显示的迟到回报，不能算解锁后的补出。
func TestStaleReportIsNotRestore(t *testing.T) {
	r := newRig(t, Options{AllowControl: true, Console: ConsoleLocked})
	g := find[Allowed](t, r.req("a1", alice)).Grant
	r.launch("a1", g)
	stale := r.seqs["a1"]
	r.console(ConsoleDesktop)
	r.do(BannerShown{ID: "a1", Seq: stale, Now: r.now})
	if e := find[Ended](t, r.fire(TimerRestore)); e.Code != "BANNER_FAILED" {
		t.Fatalf("旧回报不算补出，到点要结束：%+v", e)
	}
}

// 例外里后台模式断开不结束会话；普通桌面上断开照旧结束（单向门 U-4）。
func TestAgentLostOnlyCountsOnDesktop(t *testing.T) {
	r := ownerSession(t)
	r.console(ConsoleNoUser)
	none[Ended](t, r.do(AgentLost{Now: r.now}))
	r.console(ConsoleDesktop)
	r.shown("a1")
	if e := find[Ended](t, r.do(AgentLost{Now: r.now})); e.Code != "BANNER_FAILED" {
		t.Fatalf("普通桌面上后台模式断开要结束：%+v", e)
	}
}

// 补出计时器和放行码计时器各算各的：补出了，放行码 60 秒没用照样结束。
func TestRestoreTimerIndependentOfGrantTimer(t *testing.T) {
	r := newRig(t, Options{AllowControl: true, Console: ConsoleLocked})
	r.req("a1", alice) // 不开流，放行码一直没用
	r.console(ConsoleDesktop)
	r.shown("a1")
	if e := find[Ended](t, r.fire(TimerGrant)); e.Code != "GRANT_INVALID" {
		t.Fatalf("放行码 60 秒没用要结束：%+v", e)
	}
}

// 宽限中解锁：补出的提示条照样带“（正在重连）”。
func TestUnlockDuringGraceKeepsReconnecting(t *testing.T) {
	r := ownerSession(t)
	r.do(StreamEnded{FP: "fp-a1", Now: r.now})
	r.console(ConsoleLocked)
	if b := find[ShowBanner](t, r.console(ConsoleDesktop)); !b.Reconnecting {
		t.Fatalf("宽限中补出的提示条要带正在重连：%+v", b)
	}
}

// 锁屏、解锁时没有会话：什么也不做，下一次请求照常等提示条。
func TestConsoleChangesWithoutSession(t *testing.T) {
	r := open(t)
	r.console(ConsoleLocked)
	if es := r.console(ConsoleDesktop); len(es) != 0 {
		t.Fatalf("没有会话时解锁不该有动作：%+v", es)
	}
	none[Allowed](t, r.req("a1", alice))
}
