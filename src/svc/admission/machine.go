// Package admission 是被控端的准入状态机：谁能控制这台电脑、什么时候放行、会话什么时候结束
// （R-003、R-006、R-012、R-018，单向门 U-2、U-4；状态图见 specs/001-一体化远控/design.md「状态图」）。
//
// 准入状态只归这个包写（单一写入者）：组网服务里一个协程按到达顺序把事件交给 Machine.Handle，
// 拿回要做的动作（回复控制端、显示提示条、踢人、定时……）去执行。Machine 不碰网络、不读时钟，
// 时间随事件带进来，所以能用假时钟逐步测试。
//
// 这套规则经第 4 步穷举验证（specs/001-一体化远控/verification/admission_model.py），
// 这里每个事件对应模型里的一步；改规则先改模型并重跑 run_all.py（项目 skill admission-model-check）。
// iPhone 不经 RequestControl 直接开流（K-11）：组网服务代它发起一次本人请求（Requester.Phone），状态机里和本人电脑同一条路。
//
// 提示条例外（R-012、D-16，design.md「提示条判定规则」，模型里的锁屏 / 注销故障和修复 F5）：控制台在锁屏、
// 安全桌面、登录界面时画不出提示条，等提示条时直接进会话中，后台模式断开也不结束会话；回到普通桌面后重发提示条，
// 解锁限 1 秒、刚登录限 3 秒补出，没补出就结束（BANNER_FAILED）。
package admission

import (
	"time"

	"meridiandesk/svc/timing"
)

// PersonID 是 Tailscale 用户编号，准入只按它认人（单向门 U-3），显示名会变、不可信。
type PersonID string

// CertFP 是推流客户端证书的 SHA-256 指纹（小写十六进制）。
type CertFP string

// Addr 是控制端的组网地址（不含端口），来自 TCP 对端地址，不来自消息内容。
type Addr string

// RequestID 是控制端生成的请求编号，重复送达的同一请求只处理一次。
type RequestID string

// GrantToken 是一次性放行码。
type GrantToken string

// How 是这次会话凭什么放行的，写进连接记录，也决定本机是不是“被非本人控制”（单向门 U-10）。
type How string

const (
	HowOwn    How = "own"    // 本人账号
	HowAlways How = "always" // 总是允许此人
	HowAsked  How = "asked"  // 电脑前的人点了允许
	HowPhone  How = "phone"  // 本机主人用 PIN 配对过的 iPhone（R-019，K-11）
)

// Mode 是状态图里的状态。
type Mode int

const (
	Idle       Mode = iota // 空闲
	Asking                 // 询问中：队首在等电脑前的人回答
	WaitBanner             // 等提示条：已决定放行，等后台模式回报提示条已显示
	InSession              // 会话中
	Grace                  // 宽限：推流断了，等同一控制端 60 秒内重新开流
	Closing                // 收尾中：已下令踢掉，等推流进程回报 Kicked（第 4 步 F1）
)

// Requester 是请求控制的人，全部来自 WhoIs。
type Requester struct {
	Person PersonID
	Name   string // 显示名，只用于显示（BUSY 的“正在被 X 控制”、提示条）
	Login  string // 登录名（邮箱），只用于允许弹窗：显示名谁都能改，登录名冒充不了
	Device string // 控制端电脑名
	Owner  bool   // 和这台电脑是同一个组网账号
	// Phone：已配对的 iPhone 开流（R-019）。它不调 RequestControl，由组网服务代它发起一次本人请求（node/pairing.go），
	// 规则和本人电脑完全一样（不问、先等提示条），只有连接记录里写“phone”。Phone 为真时 Owner 一定为真。
	Phone bool
	// Direct：经公网直连入口来的（R-036）。Person 是“direct:”加证书指纹，名字和电脑名是对方自报的；Owner 一定为假。
	// 准入规则和组网里的被分享人一样（问、总是允许），只是不会因为“从组网里消失”被当成收回分享。
	Direct bool
}

// Request 是一次请求控制。
type Request struct {
	ID      RequestID
	From    Requester
	FP      CertFP // 控制端这次要用的推流客户端证书指纹
	Addr    Addr
	Display uint32 // 想要的显示器，0 表示主显示器
}

// Options 是新建 Machine 的参数。
type Options struct {
	AllowControl bool              // 「允许被控」开着没有（settings.json）
	Console      Console           // 开机时控制台的样子（Win 重启后停在登录界面也能被连，R-011）
	AlwaysAllow  []PersonID        // 勾过“总是允许”的人（trust.json）
	NewToken     func() GrantToken // 生成放行码；生产用 crypto/rand，测试用固定序列
}

// Machine 是准入状态机。零值不可用，用 New。
type Machine struct {
	mode   Mode
	gen    uint64     // 每进一个有计时的阶段加一；计时器带着它，到点时不等于当前值就是过期的
	cur    *Request   // 等提示条、会话中、宽限、收尾中时的那一个
	how    How        // cur 凭什么放行
	queue  []*Request // 还没轮到的请求，队首在询问中时就是正在问的那个
	grant  GrantToken
	used   bool // 放行码用过了：会话绑定到（cur.FP，cur.Addr）
	allow  bool
	always map[PersonID]bool
	token  func() GrantToken
	done   map[RequestID]time.Time // 已经回过 Refused / Ended 的请求和回的时间，重复送达不再处理

	console   Console
	seq       uint32 // 最近一次要求回报的 ShowBanner 的编号；只认带着它的回报（F4、F5）
	restoring bool   // 例外结束了，正在限时等提示条补出
	rgen      uint64 // TimerRestore 的代数，和 gen 分开（会话中的放行码计时器还在跑）
}

// New 返回一个空闲的状态机。
func New(o Options) *Machine {
	m := &Machine{mode: Idle, allow: o.AllowControl, always: map[PersonID]bool{}, token: o.NewToken,
		done: map[RequestID]time.Time{}, console: o.Console}
	for _, p := range o.AlwaysAllow {
		m.always[p] = true
	}
	return m
}

// Mode 返回当前状态。
func (m *Machine) Mode() Mode { return m.mode }

// Controller 返回正在控制本机的人和凭什么放行的（会话中、宽限、收尾中）；没人控制时 ok 为 false。
// ipc 包用它判断本机是不是被非本人控制（单向门 U-10），peer 包用它填 Status.controlled_by。
func (m *Machine) Controller() (who Requester, how How, ok bool) {
	switch m.mode {
	case InSession, Grace, Closing:
		return m.cur.From, m.how, true
	}
	return Requester{}, "", false
}

// Session 返回进行中的会话（会话中、重连宽限）；没有时 ok 为 false。剪贴板只在这时同步，
// 而且被控端只收这个请求的控制端（Addr）发来的（D-13，单向门 U-9）。
func (m *Machine) Session() (Request, bool) {
	if m.mode == InSession || m.mode == Grace {
		return *m.cur, true
	}
	return Request{}, false
}

// Attached 返回控制端还接得回去的那个请求（会话中、宽限、收尾中）：控制端断网后用同一请求编号重连（R-018），
// 收尾中也接回，让它收到最后的 Ended。只读，不改状态。
func (m *Machine) Attached() (Request, bool) {
	switch m.mode {
	case InSession, Grace, Closing:
		return *m.cur, true
	}
	return Request{}, false
}

// Guests 返回此刻排着、等提示条、会话中的非本人请求者（同一个人可能出现多次）。只读。
// 组网服务拿它和“总是允许”名单一起看谁的分享被收回了（design.md「收回分享」）。
func (m *Machine) Guests() []Requester {
	var out []Requester
	if m.cur != nil && !m.cur.From.Owner {
		out = append(out, m.cur.From)
	}
	for _, q := range m.queue {
		if !q.From.Owner {
			out = append(out, q.From)
		}
	}
	return out
}

// Handle 处理一个事件，返回调用方要按顺序执行的动作。
func (m *Machine) Handle(ev Event) []Effect {
	o := &out{before: m.askIDs()}
	switch e := ev.(type) {
	case Requested:
		m.request(o, e)
	case Canceled:
		m.cancel(o, e)
	case Answered:
		m.answer(o, e)
	case BannerShown:
		// 只认当前这次请求、当前这次显示的回报：上一次请求、锁屏前那次显示的迟到回报都不算（第 4 步 F4、F5）
		if m.cur == nil || m.cur.ID != e.ID || e.Seq != m.seq {
			break
		}
		switch {
		case m.mode == WaitBanner:
			m.toSession(o, e.Now)
		case m.restoring && (m.mode == InSession || m.mode == Grace):
			m.restoring = false
			m.rgen++ // 补出了，作废补出计时器
		}
	case Authorize:
		m.authorize(o, e)
	case StreamEnded:
		// 推流断开只开始宽限，不结束会话：调画质、切显示器时 Moonlight 也会断开再开流（R-018）
		if m.mode == InSession && m.used && m.cur.FP == e.FP {
			m.enter(o, Grace, TimerGrace, e.Now.Add(timing.ReconnectGrace))
			o.add(ShowBanner{ID: m.cur.ID, Seq: m.seq, From: m.cur.From, Reconnecting: true})
		}
	case DisplaySwitched:
		// 记下当前显示器：之后重连、调画质重开流时 AuthorizeStream 回它，不会切回原来那块（一致性检查 Q6）
		if (m.mode == InSession || m.mode == Grace) && m.cur.ID == e.ID {
			m.cur.Display = e.Display
			o.add(SwitchDisplay{Display: e.Display})
		}
	case Kicked:
		if m.mode == Closing && m.cur.FP == e.FP {
			m.finishClosing(o, e.Now)
		}
	case HostEnded:
		switch m.mode {
		case WaitBanner:
			// 提示条已经弹出、回报还没到时点了断开：按拒绝处理，不能等回报到了照样放行（一致性检查一般 6）
			m.end(o, "DENIED", e.Now)
		case InSession, Grace:
			m.end(o, "ENDED_BY_HOST", e.Now)
		}
	case ControllerEnded:
		if (m.mode == InSession || m.mode == Grace) && m.cur.ID == e.ID {
			m.end(o, "", e.Now)
		}
	case ShareRevoked:
		m.revoke(o, e)
	case AlwaysSet:
		m.setAlways(o, e)
	case AllowControlChanged:
		m.setAllow(o, e)
	case AgentLost:
		// 后台模式没了，提示条也就没了：不算例外，结束（单向门 U-4，design.md「提示条判定规则」第 1 条）。
		// 控制台本来就在例外里（注销到登录界面时后台模式随用户会话退出）不结束，回到普通桌面后由补出计时把关。
		if m.console == ConsoleDesktop && (m.mode == WaitBanner || m.mode == InSession || m.mode == Grace) {
			m.end(o, "BANNER_FAILED", e.Now)
		}
	case ConsoleChanged:
		m.consoleChanged(o, e)
	case TimerFired:
		m.timer(o, e)
	}
	if after := m.askIDs(); !sameIDs(o.before, after) {
		o.add(AskQueue{Asks: m.asks()})
	}
	m.remember(o.effects, at(ev))
	return o.effects
}

// remember 记下这次结束了的请求编号，并忘掉超过 timing.RequestIDMemory 的。
// 只看“还在等的请求”去重不够：被拒的请求重复送达会重新排队、重新弹窗（一致性检查一般 7，api.md 去重规则）。
func (m *Machine) remember(es []Effect, now time.Time) {
	for id, t := range m.done {
		if now.Sub(t) > timing.RequestIDMemory {
			delete(m.done, id)
		}
	}
	for _, e := range es {
		switch v := e.(type) {
		case Refused:
			m.done[v.To] = now
		case Ended:
			m.done[v.To] = now
		}
	}
}

func (m *Machine) request(o *out, e Requested) {
	r := e.Request
	if m.known(r.ID) {
		return // 重复送达只处理一次
	}
	switch {
	case !m.allow:
		o.add(Refused{To: r.ID, Code: "NOT_OPEN"})
	case m.mode == InSession || m.mode == Grace || m.mode == Closing:
		// 有会话才回 BUSY；等提示条期间来的请求排队，提示条失败时它们还有机会（R-006 第 4 条）
		o.add(Refused{To: r.ID, Code: "BUSY", Detail: m.cur.From.Name})
	default:
		m.queue = append(m.queue, &r)
		o.add(Queued{To: r.ID, Position: len(m.queue)})
		if m.mode == Idle {
			m.startNext(o, e.Now)
		}
	}
}

func (m *Machine) cancel(o *out, e Canceled) {
	if i := m.indexOf(e.ID); i >= 0 {
		head := i == 0 && m.mode == Asking
		m.queue = append(m.queue[:i], m.queue[i+1:]...)
		o.add(Refused{To: e.ID, Code: "CANCELED"})
		if head {
			m.startNext(o, e.Now)
		}
		return
	}
	if m.mode == WaitBanner && m.cur.ID == e.ID {
		m.end(o, "CANCELED", e.Now)
	}
}

func (m *Machine) answer(o *out, e Answered) {
	if m.mode != Asking || m.queue[0].ID != e.ID {
		return // 弹窗已经过期（超时、取消、被别的事件换掉）
	}
	head := m.queue[0]
	m.queue = m.queue[1:]
	if !e.Allow {
		o.add(Refused{To: head.ID, Code: "DENIED"})
		m.startNext(o, e.Now)
		return
	}
	if e.Always {
		m.always[head.From.Person] = true
		o.add(SetAlwaysAllow{Person: head.From.Person, Name: head.From.Name, On: true})
	}
	m.cur, m.how = head, HowAsked
	m.showBanner(o, e.Now)
}

// startNext 让队首开始：要问的进询问中，不用问的直接等提示条；队列空就回空闲。
func (m *Machine) startNext(o *out, now time.Time) {
	m.cur = nil
	if len(m.queue) == 0 {
		m.mode = Idle
		m.gen++
		return
	}
	head := m.queue[0]
	if !head.From.Owner && !m.always[head.From.Person] {
		m.enter(o, Asking, TimerAsk, now.Add(timing.AskTimeout))
		return
	}
	m.queue = m.queue[1:]
	m.cur, m.how = head, HowAlways
	switch {
	case head.From.Phone:
		m.how = HowPhone
	case head.From.Owner:
		m.how = HowOwn
	}
	m.showBanner(o, now)
}

// showBanner：先显示提示条、收到回报才放行（单向门 U-4）。控制台在例外里时画不出来，判定为例外直接进会话中，
// 提示条照样发给后台模式（锁屏时它还在），回到普通桌面后再要它补出。
func (m *Machine) showBanner(o *out, now time.Time) {
	m.seq++
	o.add(ShowBanner{ID: m.cur.ID, Seq: m.seq, From: m.cur.From})
	if m.console != ConsoleDesktop {
		m.toSession(o, now)
		return
	}
	m.enter(o, WaitBanner, TimerBanner, now.Add(timing.BannerTimeout))
}

// consoleChanged：进例外时停掉补出计时（等提示条的判定为例外）；回到普通桌面时，会话中、宽限中的提示条要限时补出。
func (m *Machine) consoleChanged(o *out, e ConsoleChanged) {
	prev := m.console
	m.console = e.Console
	if e.Console != ConsoleDesktop {
		m.restoring = false
		m.rgen++
		if m.mode == WaitBanner {
			m.toSession(o, e.Now)
		}
		return
	}
	if prev == ConsoleDesktop || (m.mode != InSession && m.mode != Grace) {
		return
	}
	limit := timing.BannerRestore
	if prev == ConsoleNoUser {
		limit = timing.BannerRestoreAfterLogin
	}
	m.seq++
	o.add(ShowBanner{ID: m.cur.ID, Seq: m.seq, From: m.cur.From, Reconnecting: m.mode == Grace})
	m.restoring = true
	m.rgen++
	o.add(Arm{Timer: Timer{Kind: TimerRestore, Gen: m.rgen, At: e.Now.Add(limit)}})
}

func (m *Machine) toSession(o *out, now time.Time) {
	m.grant, m.used = m.token(), false
	o.add(Allowed{To: m.cur.ID, Grant: m.grant})
	// 进了会话，队列里其余请求才全部结束（T-R006-7）
	for _, q := range m.queue {
		o.add(Refused{To: q.ID, Code: "BUSY", Detail: m.cur.From.Name})
	}
	m.queue = nil
	m.enter(o, InSession, TimerGrant, now.Add(timing.GrantTTL))
}

// authorize 是 hostctl.AuthorizeStream 的判断（design.md「请求控制和放行」第 4、5 条，实验 E5 验证过）：
// 放行码第一次用时会话绑定到（证书指纹，组网地址）；之后同一对再开流、TLS 校验一律放行，不用放行码。
func (m *Machine) authorize(o *out, e Authorize) {
	match := (m.mode == InSession || m.mode == Grace) && m.cur.FP == e.FP && m.cur.Addr == e.Addr
	ok := match
	if match && e.Launch && !m.used {
		ok = e.Grant != "" && e.Grant == m.grant
		if ok {
			m.used = true
			o.add(Record{ID: m.cur.ID, From: m.cur.From, How: m.how, At: e.Now})
		}
	}
	if !ok {
		code := "GRANT_INVALID"
		if (m.mode == InSession || m.mode == Grace || m.mode == Closing) && !match {
			code = "BUSY"
		}
		o.add(AuthorizeReply{Code: code})
		return
	}
	if e.Launch && m.mode == Grace {
		m.enter(o, InSession, timerNone, time.Time{})                 // 宽限内重新开流，回到会话；宽限计时器随之作废
		o.add(ShowBanner{ID: m.cur.ID, Seq: m.seq, From: m.cur.From}) // 去掉“（正在重连）”
	}
	o.add(AuthorizeReply{Allowed: true, Display: m.cur.Display})
}

// end 结束等提示条、会话中、宽限。
// 会话和宽限要先踢掉推流、等推流进程回报 Kicked，才收提示条、放下一个（第 4 步 F1）；
// 等提示条时还没有放行码，不可能有画面，直接收提示条。
func (m *Machine) end(o *out, code string, now time.Time) {
	m.restoring = false
	m.rgen++
	if m.mode == WaitBanner {
		o.add(Refused{To: m.cur.ID, Code: code})
		o.add(HideBanner{ID: m.cur.ID})
		m.startNext(o, now)
		return
	}
	o.add(Ended{To: m.cur.ID, Code: code})
	o.add(Kick{FP: m.cur.FP})
	m.grant, m.used = "", false
	m.enter(o, Closing, TimerKick, now.Add(timing.KickAckTimeout))
}

func (m *Machine) finishClosing(o *out, now time.Time) {
	o.add(HideBanner{ID: m.cur.ID})
	m.startNext(o, now)
}

func (m *Machine) revoke(o *out, e ShareRevoked) {
	if m.always[e.Person] {
		delete(m.always, e.Person)
		o.add(SetAlwaysAllow{Person: e.Person, On: false})
	}
	headGone := false
	keep := m.queue[:0]
	for i, q := range m.queue {
		if q.From.Person == e.Person {
			o.add(Refused{To: q.ID, Code: "SHARE_REVOKED"})
			headGone = headGone || i == 0
			continue
		}
		keep = append(keep, q)
	}
	m.queue = keep
	switch {
	case m.cur != nil && m.cur.From.Person == e.Person && m.mode != Closing:
		m.end(o, "SHARE_REVOKED", e.Now)
	case m.mode == Asking && headGone:
		m.startNext(o, e.Now)
	}
}

// setAlways 是分享管理里的“总是允许”开关。只改以后的请求：正在等提示条、会话中的那一个照旧（它的 how 不变）。
// 例外：打开时这个人正弹着允许窗口，主人在本机打开了总是允许，等于点了允许——否则他的弹窗会从队列里消失
// （asks 不列总是允许的人），却还占着队首空等 60 秒。关掉时他要是排在队里，轮到时照常弹窗。
func (m *Machine) setAlways(o *out, e AlwaysSet) {
	if m.always[e.Person] == e.On {
		return
	}
	if e.On {
		m.always[e.Person] = true
		o.add(SetAlwaysAllow{Person: e.Person, Name: e.Name, On: true})
	} else {
		delete(m.always, e.Person)
		o.add(SetAlwaysAllow{Person: e.Person, On: false})
	}
	if e.On && m.mode == Asking && m.queue[0].From.Person == e.Person {
		head := m.queue[0]
		m.queue = m.queue[1:]
		m.cur, m.how = head, HowAlways
		m.showBanner(o, e.Now)
	}
}

func (m *Machine) setAllow(o *out, e AllowControlChanged) {
	m.allow = e.On
	if e.On {
		return
	}
	for _, q := range m.queue {
		o.add(Refused{To: q.ID, Code: "NOT_OPEN"})
	}
	m.queue = nil
	switch m.mode {
	case Asking:
		m.startNext(o, e.Now)
	case WaitBanner, InSession, Grace:
		m.end(o, "NOT_OPEN", e.Now)
	}
}

func (m *Machine) timer(o *out, e TimerFired) {
	if e.Timer.Kind == TimerRestore {
		if e.Timer.Gen == m.rgen && m.restoring && (m.mode == InSession || m.mode == Grace) {
			m.end(o, "BANNER_FAILED", e.Timer.At)
		}
		return
	}
	if e.Timer.Gen != m.gen {
		return // 过期的计时器：那个阶段已经过去了
	}
	now := e.Timer.At
	switch e.Timer.Kind {
	case TimerAsk:
		head := m.queue[0]
		m.queue = m.queue[1:]
		o.add(Refused{To: head.ID, Code: "NO_ANSWER"})
		m.startNext(o, now)
	case TimerBanner:
		m.end(o, "BANNER_FAILED", now)
	case TimerGrant:
		if !m.used {
			m.end(o, "GRANT_INVALID", now)
		}
	case TimerGrace:
		m.end(o, "RECONNECT_TIMEOUT", now)
	case TimerKick:
		// 推流进程 5 秒没回报：重启它。执行方要等旧进程真正退出（画面一定停了）再交下一个事件，
		// 所以这里可以当作已经踢掉。
		o.add(RestartHost{})
		m.finishClosing(o, now)
	}
}

// enter 进入一个状态；kind 不是 timerNone 时同时定一个到 at 的计时器。
func (m *Machine) enter(o *out, mode Mode, kind TimerKind, at time.Time) {
	m.mode = mode
	m.gen++
	if kind != timerNone {
		o.add(Arm{Timer: Timer{Kind: kind, Gen: m.gen, At: at}})
	}
}

func (m *Machine) known(id RequestID) bool {
	_, ended := m.done[id]
	return ended || m.indexOf(id) >= 0 || (m.cur != nil && m.cur.ID == id)
}

func (m *Machine) indexOf(id RequestID) int {
	for i, q := range m.queue {
		if q.ID == id {
			return i
		}
	}
	return -1
}

// askIDs 是允许弹窗队列的请求编号。只在询问中时有：等提示条、会话中时排着的请求还没轮到问，
// 弹窗不能提前弹出来。
func (m *Machine) askIDs() []RequestID {
	var ids []RequestID
	for _, q := range m.asks() {
		ids = append(ids, q.ID)
	}
	return ids
}

// asks 是推给后台模式的允许弹窗队列，队首是正在问的那个。排着的本人和总是允许的人不放进去：
// 轮到他们时直接放行，不弹窗（design.md「允许弹窗」）。
func (m *Machine) asks() []Request {
	if m.mode != Asking {
		return nil
	}
	var out []Request
	for _, q := range m.queue {
		if !q.From.Owner && !m.always[q.From.Person] {
			out = append(out, *q)
		}
	}
	return out
}

func sameIDs(a, b []RequestID) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

type out struct {
	before  []RequestID
	effects []Effect
}

func (o *out) add(e Effect) { o.effects = append(o.effects, e) }
