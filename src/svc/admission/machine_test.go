// 准入状态机的单元测试。用例按设计的状态图和第 4 步模型检查查出的三条出错路径（F1、F2、F4）写
// （specs/001-一体化远控/design.md「状态图」「状态机验证」）；F2 在推流进程里，这里不测。
// 时长写字面数字，不引用 timing 包：有人改了常量，测试要红，提醒他先改需求。
package admission

import (
	"fmt"
	"testing"
	"time"
)

var t0 = time.Date(2026, 12, 8, 10, 0, 0, 0, time.UTC)

var (
	alice = Requester{Person: "u-alice", Name: "alice", Device: "alice-mbp", Owner: true}
	bob   = Requester{Person: "u-bob", Name: "bob", Device: "bob-pc"}
	carol = Requester{Person: "u-carol", Name: "carol", Device: "carol-pc"}
)

// rig 驱动一台状态机：记着现在几点、最近一次的动作、每种计时器最后一次定的时间。
type rig struct {
	t      *testing.T
	m      *Machine
	now    time.Time
	last   []Effect
	timers map[TimerKind]Timer
	seqs   map[RequestID]uint32 // 每个请求最近一次 ShowBanner 带的编号，后台模式回报时带回
	n      int
}

func newRig(t *testing.T, o Options) *rig {
	r := &rig{t: t, now: t0, timers: map[TimerKind]Timer{}, seqs: map[RequestID]uint32{}}
	o.NewToken = func() GrantToken { r.n++; return GrantToken(fmt.Sprintf("tok%d", r.n)) }
	r.m = New(o)
	return r
}

func open(t *testing.T) *rig { return newRig(t, Options{AllowControl: true}) }

func (r *rig) do(ev Event) []Effect {
	r.last = r.m.Handle(ev)
	for _, e := range r.last {
		switch v := e.(type) {
		case Arm:
			r.timers[v.Timer.Kind] = v.Timer
		case ShowBanner:
			r.seqs[v.ID] = v.Seq
		}
	}
	return r.last
}

func (r *rig) after(d time.Duration) { r.now = r.now.Add(d) }

func (r *rig) req(id string, who Requester) []Effect {
	return r.do(Requested{Request: Request{ID: RequestID(id), From: who, FP: CertFP("fp-" + id), Addr: Addr("addr-" + id)}, Now: r.now})
}

// fire 让某种计时器到点（时间拨到它定的时刻）。
func (r *rig) fire(k TimerKind) []Effect {
	tm, ok := r.timers[k]
	if !ok {
		r.t.Fatalf("没有定过计时器 %v", k)
	}
	r.now = tm.At
	return r.do(TimerFired{Timer: tm})
}

// shown 是后台模式按最近一次 ShowBanner 回报。
func (r *rig) shown(id string) []Effect {
	return r.do(BannerShown{ID: RequestID(id), Seq: r.seqs[RequestID(id)], Now: r.now})
}

func (r *rig) launch(id string, grant GrantToken) AuthorizeReply {
	return reply(r.t, r.do(Authorize{FP: CertFP("fp-" + id), Addr: Addr("addr-" + id), Grant: grant, Launch: true, Now: r.now}))
}

// session 让 id 走完“请求 → 提示条显示 → 带放行码开流”，返回用掉的放行码。
func (r *rig) session(id string, who Requester) GrantToken {
	r.req(id, who)
	if !who.Owner {
		r.do(Answered{ID: RequestID(id), Allow: true, Now: r.now})
	}
	g := find[Allowed](r.t, r.shown(id)).Grant
	if rep := r.launch(id, g); !rep.Allowed {
		r.t.Fatalf("%s 带放行码开流被拒：%+v", id, rep)
	}
	return g
}

func reply(t *testing.T, es []Effect) AuthorizeReply { return find[AuthorizeReply](t, es) }

func find[T Effect](t *testing.T, es []Effect) T {
	t.Helper()
	for _, e := range es {
		if v, ok := e.(T); ok {
			return v
		}
	}
	var zero T
	t.Fatalf("动作里没有 %T：%+v", zero, es)
	return zero
}

func none[T Effect](t *testing.T, es []Effect) {
	t.Helper()
	for _, e := range es {
		if _, ok := e.(T); ok {
			t.Fatalf("不该有 %T：%+v", e, es)
		}
	}
}

func refusedCode(t *testing.T, es []Effect, id string) string {
	t.Helper()
	for _, e := range es {
		if v, ok := e.(Refused); ok && v.To == RequestID(id) {
			return v.Code
		}
	}
	t.Fatalf("%s 没被拒：%+v", id, es)
	return ""
}

func TestOwnerShowsBannerBeforeAllowing(t *testing.T) {
	r := open(t)
	es := r.req("a1", alice)
	if find[ShowBanner](t, es).ID != "a1" {
		t.Fatal("本人请求要先显示提示条")
	}
	none[Allowed](t, es)  // 单向门 U-4：没回报就不放行
	none[AskQueue](t, es) // 本人不用问
	es = r.shown("a1")
	if g := find[Allowed](t, es).Grant; g == "" {
		t.Fatal("提示条回报后要发放行码")
	}
	if r.m.Mode() != InSession {
		t.Fatalf("要进会话中，现在 %v", r.m.Mode())
	}
}

func TestBannerNotShownWithin2sRefuses(t *testing.T) {
	r := open(t)
	r.req("a1", alice)
	if tm := r.timers[TimerBanner]; tm.At != t0.Add(2*time.Second) {
		t.Fatalf("提示条要在 2 秒内回报，定的是 %v", tm.At.Sub(t0))
	}
	es := r.fire(TimerBanner)
	if refusedCode(t, es, "a1") != "BANNER_FAILED" {
		t.Fatal("2 秒没回报要回 BANNER_FAILED")
	}
	find[HideBanner](t, es)
	none[Kick](t, es) // 还没放行码，不可能有画面
	if r.m.Mode() != Idle {
		t.Fatalf("要回空闲，现在 %v", r.m.Mode())
	}
}

func TestGrantBindsCertAndAddress(t *testing.T) {
	r := open(t)
	r.req("a1", alice)
	g := find[Allowed](t, r.shown("a1")).Grant
	// 放行码没用之前，同一对（指纹，地址）的 TLS 校验放行（实验 E5）
	if !reply(t, r.do(Authorize{FP: "fp-a1", Addr: "addr-a1", Now: r.now})).Allowed {
		t.Fatal("有未用放行码时 TLS 校验要放行")
	}
	if rep := r.launch("a1", "wrong"); rep.Allowed || rep.Code != "GRANT_INVALID" {
		t.Fatalf("错的放行码要拒：%+v", rep)
	}
	if !r.launch("a1", g).Allowed {
		t.Fatal("对的放行码要放行")
	}
	find[Record](t, r.last) // 会话建立才记连接记录
	// 会话中同一对再开流（调画质）不用放行码
	if !r.launch("a1", "").Allowed {
		t.Fatal("会话中再开流不用放行码")
	}
	// 换证书、换地址：拒（实验 E5 用例 4、5）
	if rep := reply(t, r.do(Authorize{FP: "other", Addr: "addr-a1", Launch: true, Now: r.now})); rep.Allowed || rep.Code != "BUSY" {
		t.Fatalf("换证书要回 BUSY：%+v", rep)
	}
	if rep := reply(t, r.do(Authorize{FP: "fp-a1", Addr: "other", Launch: true, Now: r.now})); rep.Allowed || rep.Code != "BUSY" {
		t.Fatalf("换地址要回 BUSY：%+v", rep)
	}
}

func TestGrantUnusedFor60sEndsSession(t *testing.T) {
	r := open(t)
	r.req("a1", alice)
	r.shown("a1")
	if tm := r.timers[TimerGrant]; tm.At != t0.Add(60*time.Second) {
		t.Fatalf("放行码 60 秒有效，定的是 %v", tm.At.Sub(t0))
	}
	es := r.fire(TimerGrant)
	if find[Ended](t, es).Code != "GRANT_INVALID" {
		t.Fatalf("放行码过期要结束会话：%+v", es)
	}
}

func TestReconnectWithinGrace(t *testing.T) {
	r := open(t)
	r.session("a1", alice)
	r.do(StreamEnded{FP: "fp-a1", Now: r.now})
	if r.m.Mode() != Grace {
		t.Fatalf("推流断开只开始宽限，现在 %v", r.m.Mode())
	}
	if refusedCode(t, r.req("c1", carol), "c1") != "BUSY" {
		t.Fatal("宽限期内别人请求要回 BUSY（不让别人插进来，R-018）")
	}
	r.after(59 * time.Second)
	if !r.launch("a1", "").Allowed {
		t.Fatal("宽限内同一控制端重新开流要放行")
	}
	if r.m.Mode() != InSession {
		t.Fatalf("重新开流后回到会话中，现在 %v", r.m.Mode())
	}
}

func TestGraceTimeoutEnds(t *testing.T) {
	r := open(t)
	r.session("a1", alice)
	r.do(StreamEnded{FP: "fp-a1", Now: r.now})
	if tm := r.timers[TimerGrace]; tm.At != r.now.Add(60*time.Second) {
		t.Fatal("宽限 60 秒")
	}
	es := r.fire(TimerGrace)
	if find[Ended](t, es).Code != "RECONNECT_TIMEOUT" || find[Kick](t, es).FP != "fp-a1" {
		t.Fatalf("宽限到点要结束并踢掉：%+v", es)
	}
}

// F1：会话结束后，推流进程回报“已踢掉”之前，不收提示条、不放下一个人（否则会有两路画面）。
func TestF1NextWaitsForKicked(t *testing.T) {
	r := open(t)
	r.session("b1", bob)
	es := r.do(HostEnded{Now: r.now})
	if find[Ended](t, es).Code != "ENDED_BY_HOST" || find[Kick](t, es).FP != "fp-b1" {
		t.Fatalf("点断开要通知控制端并踢掉：%+v", es)
	}
	none[HideBanner](t, es)
	if r.m.Mode() != Closing {
		t.Fatalf("要进收尾中，现在 %v", r.m.Mode())
	}
	es = r.req("a1", alice)
	if refusedCode(t, es, "a1") != "BUSY" {
		t.Fatal("收尾中本人请求要回 BUSY")
	}
	none[ShowBanner](t, es)
	es = r.do(Kicked{FP: "fp-b1", Now: r.now})
	if find[HideBanner](t, es).ID != "b1" || r.m.Mode() != Idle {
		t.Fatalf("Kicked 到了才收提示条：%+v，%v", es, r.m.Mode())
	}
}

func TestKickNotAckedRestartsHost(t *testing.T) {
	r := open(t)
	r.session("a1", alice)
	r.do(HostEnded{Now: r.now})
	if tm := r.timers[TimerKick]; tm.At != r.now.Add(5*time.Second) {
		t.Fatal("等 Kicked 5 秒")
	}
	es := r.fire(TimerKick)
	find[RestartHost](t, es)
	find[HideBanner](t, es)
}

// F4：上一次请求的迟到回报不能让这一次放行。
func TestF4StaleBannerReportIgnored(t *testing.T) {
	r := open(t)
	r.req("a1", alice)
	es := r.do(AgentLost{Now: r.now})
	if refusedCode(t, es, "a1") != "BANNER_FAILED" {
		t.Fatal("后台模式没了要回 BANNER_FAILED")
	}
	r.req("a2", alice)
	none[Allowed](t, r.shown("a1"))
	if r.m.Mode() != WaitBanner {
		t.Fatalf("迟到回报后还在等提示条，现在 %v", r.m.Mode())
	}
	find[Allowed](t, r.shown("a2"))
}

func TestAskQueueAndBusyOnlyWithSession(t *testing.T) {
	r := open(t)
	es := r.req("b1", bob)
	if q := find[AskQueue](t, es).Asks; len(q) != 1 || q[0].ID != "b1" {
		t.Fatalf("被分享人要弹允许窗：%+v", es)
	}
	es = r.req("c1", carol)
	none[Refused](t, es) // 还没有会话，排队，不回 BUSY
	if find[Queued](t, es).Position != 2 {
		t.Fatal("carol 排第 2")
	}
	es = r.do(Answered{ID: "b1", Allow: true, Now: r.now})
	if q := find[AskQueue](t, es).Asks; len(q) != 0 {
		t.Fatalf("等提示条时不弹别人的允许窗：%+v", q)
	}
	es = r.shown("b1")
	if refusedCode(t, es, "c1") != "BUSY" {
		t.Fatal("进会话后队列里的人回 BUSY（T-R006-7）")
	}
	if who, how, ok := r.m.Controller(); !ok || who.Person != "u-bob" || how != HowAsked {
		t.Fatalf("控制者要是 bob、凭允许：%v %v %v", who, how, ok)
	}
}

func TestBannerFailureGivesQueueAChance(t *testing.T) {
	r := open(t)
	r.req("a1", alice)
	r.req("c1", carol) // 等提示条期间来的请求排队
	es := r.fire(TimerBanner)
	refusedCode(t, es, "a1")
	if q := find[AskQueue](t, es).Asks; len(q) != 1 || q[0].ID != "c1" {
		t.Fatalf("提示条失败后轮到 carol：%+v", es)
	}
}

func TestDenyAndNoAnswer(t *testing.T) {
	r := open(t)
	r.req("b1", bob)
	r.req("c1", carol)
	if refusedCode(t, r.do(Answered{ID: "b1", Allow: false, Now: r.now}), "b1") != "DENIED" {
		t.Fatal("点拒绝回 DENIED")
	}
	if tm := r.timers[TimerAsk]; tm.At != r.now.Add(60*time.Second) {
		t.Fatal("下一个人重新计 60 秒")
	}
	r.after(59 * time.Second)
	if r.m.Mode() != Asking {
		t.Fatal("59 秒弹窗还在")
	}
	if refusedCode(t, r.fire(TimerAsk), "c1") != "NO_ANSWER" {
		t.Fatal("60 秒没人点回 NO_ANSWER")
	}
	if r.m.Mode() != Idle {
		t.Fatal("队列空回空闲")
	}
}

func TestAlwaysAllowSkipsAsk(t *testing.T) {
	r := open(t)
	r.req("b1", bob)
	es := r.do(Answered{ID: "b1", Allow: true, Always: true, Now: r.now})
	if s := find[SetAlwaysAllow](t, es); s.Person != "u-bob" || !s.On {
		t.Fatalf("要记下总是允许：%+v", s)
	}
	r.shown("b1")
	r.launch("b1", "tok1")
	r.do(ControllerEnded{ID: "b1", Now: r.now})
	r.do(Kicked{FP: "fp-b1", Now: r.now})
	es = r.req("b2", bob)
	none[AskQueue](t, es)
	find[ShowBanner](t, es)
	es = r.do(Requested{Request: Request{ID: "c1", From: carol}, Now: r.now})
	none[Allowed](t, es) // carol 仍然要问（T-R006-5）
}

// 分享管理里打开总是允许时，这个人正弹着允许窗口：等于点了允许，直接等提示条（不能让弹窗消失后空等 60 秒）。
func TestAlwaysSetWhileAskingLetsHimIn(t *testing.T) {
	r := open(t)
	r.req("b1", bob)
	r.req("c1", carol)
	es := r.do(AlwaysSet{Person: "u-bob", Name: "bob", On: true, Now: r.now})
	if s := find[SetAlwaysAllow](t, es); s.Person != "u-bob" || s.Name != "bob" || !s.On {
		t.Fatalf("要存盘：%+v", s)
	}
	if b := find[ShowBanner](t, es); b.ID != "b1" || r.m.Mode() != WaitBanner {
		t.Fatalf("bob 要直接等提示条：%+v %v", b, r.m.Mode())
	}
	if q := find[AskQueue](t, es).Asks; len(q) != 0 {
		t.Fatalf("carol 排在后面，还没轮到问：%+v", q)
	}
	r.shown("b1")
	if _, how, _ := r.m.Controller(); how != HowAlways {
		t.Fatalf("凭总是允许进来的：%v", how)
	}
}

// 关掉总是允许只管以后：正在进行的会话不断；下次来要问。重复关、重复开不发存盘动作。
func TestAlwaysOffAsksNextTime(t *testing.T) {
	r := newRig(t, Options{AllowControl: true, AlwaysAllow: []PersonID{"u-bob"}})
	r.session("b1", bob)
	es := r.do(AlwaysSet{Person: "u-bob", On: false, Now: r.now})
	none[Ended](t, es)
	if s := find[SetAlwaysAllow](t, es); s.On {
		t.Fatal("要存盘关掉")
	}
	none[SetAlwaysAllow](t, r.do(AlwaysSet{Person: "u-bob", On: false, Now: r.now}))
	r.do(ControllerEnded{ID: "b1", Now: r.now})
	r.do(Kicked{FP: "fp-b1", Now: r.now})
	if q := find[AskQueue](t, r.req("b2", bob)).Asks; len(q) != 1 || r.m.Mode() != Asking {
		t.Fatal("关掉后再连要问")
	}
}

func TestShareRevokedEndsAndForgets(t *testing.T) {
	r := newRig(t, Options{AllowControl: true, AlwaysAllow: []PersonID{"u-bob"}})
	r.session("b1", Requester{Person: "u-bob", Name: "bob"})
	es := r.do(ShareRevoked{Person: "u-bob", Now: r.now})
	if find[Ended](t, es).Code != "SHARE_REVOKED" || find[Kick](t, es).FP != "fp-b1" {
		t.Fatalf("收回分享要结束并踢掉：%+v", es)
	}
	if s := find[SetAlwaysAllow](t, es); s.On {
		t.Fatal("收回分享要删掉总是允许（R-006 第 5 条）")
	}
	r.do(Kicked{FP: "fp-b1", Now: r.now})
	if q := find[AskQueue](t, r.req("b2", bob)).Asks; len(q) != 1 || r.m.Mode() != Asking {
		t.Fatal("重新分享后再连又要允许")
	}
}

func TestAllowControlOff(t *testing.T) {
	r := open(t)
	r.session("a1", alice)
	r.req("c1", carol) // 会话中：BUSY
	es := r.do(AllowControlChanged{On: false, Now: r.now})
	if find[Ended](t, es).Code != "NOT_OPEN" {
		t.Fatal("关允许被控要结束会话（R-003）")
	}
	r.do(Kicked{FP: "fp-a1", Now: r.now})
	if refusedCode(t, r.req("a2", alice), "a2") != "NOT_OPEN" {
		t.Fatal("关着时请求回 NOT_OPEN")
	}
}

func TestDuplicatesHandledOnce(t *testing.T) {
	r := open(t)
	r.req("a1", alice)
	none[ShowBanner](t, r.req("a1", alice)) // 请求重复送达
	r.shown("a1")
	none[Allowed](t, r.shown("a1")) // 回报重复送达
	r.launch("a1", "tok1")
	r.do(HostEnded{Now: r.now})
	r.do(Kicked{FP: "fp-a1", Now: r.now})
	if es := r.do(Kicked{FP: "fp-a1", Now: r.now}); len(es) != 0 { // 已踢掉的回报重复送达
		t.Fatalf("重复的 Kicked 不该有动作：%+v", es)
	}
}

func TestStaleTimersIgnored(t *testing.T) {
	r := open(t)
	r.req("a1", alice)
	banner := r.timers[TimerBanner]
	r.shown("a1")
	if es := r.do(TimerFired{Timer: banner}); len(es) != 0 {
		t.Fatalf("提示条已显示，过期的 2 秒计时器不该有动作：%+v", es)
	}
	if r.m.Mode() != InSession {
		t.Fatal("还在会话中")
	}
}

func TestCancelWhileWaiting(t *testing.T) {
	r := open(t)
	r.req("b1", bob)
	r.req("c1", carol)
	if refusedCode(t, r.do(Canceled{ID: "b1", Now: r.now}), "b1") != "CANCELED" {
		t.Fatal("取消回 CANCELED")
	}
	if q := r.m.asks(); len(q) != 1 || q[0].ID != "c1" {
		t.Fatal("取消队首后轮到 carol")
	}
}

// 提示条已弹出、回报还没到时点断开：按拒绝处理，迟到的回报不能放行。
func TestHostEndsBeforeBannerReport(t *testing.T) {
	r := open(t)
	r.req("a1", alice)
	es := r.do(HostEnded{Now: r.now})
	if refusedCode(t, es, "a1") != "DENIED" {
		t.Fatal("回报前点断开按拒绝处理")
	}
	find[HideBanner](t, es)
	none[Allowed](t, r.shown("a1"))
	if r.m.Mode() != Idle {
		t.Fatalf("要回空闲，现在 %v", r.m.Mode())
	}
}

// 已经回过拒绝的请求重复送达：2 分钟内不再排队、不再弹窗；过了 2 分钟编号可以再用。
func TestRefusedRequestDuplicateIgnored(t *testing.T) {
	r := open(t)
	r.req("b1", bob)
	r.do(Answered{ID: "b1", Allow: false, Now: r.now})
	r.after(119 * time.Second)
	if es := r.req("b1", bob); len(es) != 0 {
		t.Fatalf("拒绝后重复送达不该有动作：%+v", es)
	}
	r.after(2 * time.Second)
	r.do(Canceled{ID: "zz", Now: r.now}) // 随便一个事件，让过期的编号被忘掉
	find[Queued](t, r.req("b1", bob))
}

// 排着的本人请求不进允许弹窗：轮到他时直接放行。
func TestOwnerNotInAskQueue(t *testing.T) {
	r := open(t)
	r.req("b1", bob)
	es := r.req("a1", alice)
	none[AskQueue](t, es)
	if q := r.m.asks(); len(q) != 1 || q[0].ID != "b1" {
		t.Fatalf("弹窗队列只有 bob：%+v", q)
	}
	es = r.do(Answered{ID: "b1", Allow: false, Now: r.now})
	if find[ShowBanner](t, es).ID != "a1" {
		t.Fatal("拒绝 bob 后轮到本人，直接等提示条")
	}
}

// 切显示器后重连，回的是切过去的那块（一致性检查 Q6）。
func TestDisplaySwitchSurvivesReconnect(t *testing.T) {
	r := open(t)
	r.session("a1", alice)
	if find[SwitchDisplay](t, r.do(DisplaySwitched{ID: "a1", Display: 2, Now: r.now})).Display != 2 {
		t.Fatal("要让推流进程切到显示器 2")
	}
	es := r.do(StreamEnded{FP: "fp-a1", Now: r.now})
	if !find[ShowBanner](t, es).Reconnecting {
		t.Fatal("宽限中提示条加“（正在重连）”")
	}
	rep := r.launch("a1", "")
	if !rep.Allowed || rep.Display != 2 {
		t.Fatalf("重连后还是显示器 2：%+v", rep)
	}
	if find[ShowBanner](t, r.last).Reconnecting {
		t.Fatal("重连上后去掉“（正在重连）”")
	}
	if es := r.do(DisplaySwitched{ID: "other", Display: 1, Now: r.now}); len(es) != 0 {
		t.Fatalf("不是当前会话的切换不理：%+v", es)
	}
}
