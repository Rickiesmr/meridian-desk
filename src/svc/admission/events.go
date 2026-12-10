// 准入状态机的输入（事件）和输出（动作）。每个事件带着发生时间 Now，状态机自己不读时钟。
package admission

import "time"

// Event 是交给 Machine.Handle 的一个事件。
type Event interface{ event() }

// Requested：控制端 peer.RequestControl 到达（身份已由 peer 包按 WhoIs 填好）。
type Requested struct {
	Request Request
	Now     time.Time
}

// Canceled：控制端 peer.CancelRequest，放弃还在等待的请求。
type Canceled struct {
	ID  RequestID
	Now time.Time
}

// Answered：电脑前的人回答了允许弹窗（ipc.AnswerRequest，只接受控制台用户）。
type Answered struct {
	ID     RequestID
	Allow  bool
	Always bool // 勾了“总是允许此人”
	Now    time.Time
}

// BannerShown：后台模式回报提示条已经显示（ipc.ReportBannerShown，来源已校验）。Seq 是 ShowBanner 带去的那个。
type BannerShown struct {
	ID  RequestID
	Seq uint32
	Now time.Time
}

// Authorize：推流进程问能不能放行（hostctl.AuthorizeStream）。回复是动作 AuthorizeReply。
type Authorize struct {
	FP     CertFP
	Addr   Addr
	Grant  GrantToken // 开流请求带的放行码；TLS 校验时为空
	Launch bool       // 开流请求（/launch、/resume），否则是 TLS 校验
	Now    time.Time
}

// StreamEnded：推流进程发现客户端断开（hostctl.StreamEnded）。
type StreamEnded struct {
	FP  CertFP
	Now time.Time
}

// Kicked：推流进程回报已经把这个客户端断开（hostctl.Kicked）。
type Kicked struct {
	FP  CertFP
	Now time.Time
}

// HostEnded：电脑前的人点了提示条上的“断开”（ipc.EndHostedSession）。
type HostEnded struct{ Now time.Time }

// ControllerEnded：控制端主动结束会话（peer.EndSession）。
type ControllerEnded struct {
	ID  RequestID
	Now time.Time
}

// ShareRevoked：这个人已经确认不再可见（收回分享，两次间隔 5 秒确认后才发，design.md「收回分享」）。
type ShareRevoked struct {
	Person PersonID
	Now    time.Time
}

// AlwaysSet：本机主人在分享管理里打开或关闭某人的“总是允许”（ipc.SetAlwaysAllow，打开要控制台用户，R-006 第 3 条）。
// Name 是那个人此刻的显示名，存进 trust.json 只为界面显示。
type AlwaysSet struct {
	Person PersonID
	Name   string
	On     bool
	Now    time.Time
}

// AllowControlChanged：「允许被控」开或关。
type AllowControlChanged struct {
	On  bool
	Now time.Time
}

// AgentLost：当前控制台会话里的后台模式断开了（提示条随之消失）。
type AgentLost struct{ Now time.Time }

// ConsoleChanged：控制台会话能不能画出提示条变了。只由组网服务用系统 API 判定（design.md「提示条判定规则」第 1 条），
// 后台模式没连上不算例外。
type ConsoleChanged struct {
	Console Console
	Now     time.Time
}

// Console 是控制台会话此刻的样子。
type Console int

const (
	ConsoleDesktop Console = iota // 普通桌面：提示条画得出来
	ConsoleLocked                 // 锁屏、UAC 安全桌面：后台模式还在，只是画不到屏幕上
	ConsoleNoUser                 // 登录界面：没人登录，后台模式不在
)

// DisplaySwitched：当前会话的控制端要切换采集的显示器（peer.SwitchDisplay，已按切换编号去重）。
type DisplaySwitched struct {
	ID      RequestID // 会话的请求编号
	Display uint32
	Now     time.Time
}

// TimerFired：之前 Arm 的计时器到点。
type TimerFired struct{ Timer Timer }

func (Requested) event()           {}
func (Canceled) event()            {}
func (Answered) event()            {}
func (BannerShown) event()         {}
func (Authorize) event()           {}
func (StreamEnded) event()         {}
func (Kicked) event()              {}
func (HostEnded) event()           {}
func (ControllerEnded) event()     {}
func (ShareRevoked) event()        {}
func (AlwaysSet) event()           {}
func (AllowControlChanged) event() {}
func (AgentLost) event()           {}
func (DisplaySwitched) event()     {}
func (ConsoleChanged) event()      {}
func (TimerFired) event()          {}

// at 是事件发生的时间；计时器事件按它定的时刻算。
func at(ev Event) time.Time {
	switch e := ev.(type) {
	case Requested:
		return e.Now
	case Canceled:
		return e.Now
	case Answered:
		return e.Now
	case BannerShown:
		return e.Now
	case Authorize:
		return e.Now
	case StreamEnded:
		return e.Now
	case Kicked:
		return e.Now
	case HostEnded:
		return e.Now
	case ControllerEnded:
		return e.Now
	case ShareRevoked:
		return e.Now
	case AlwaysSet:
		return e.Now
	case AllowControlChanged:
		return e.Now
	case AgentLost:
		return e.Now
	case DisplaySwitched:
		return e.Now
	case ConsoleChanged:
		return e.Now
	case TimerFired:
		return e.Timer.At
	}
	panic("admission: 未知事件")
}

// TimerKind 是计时器的用途。
type TimerKind int

const (
	timerNone    TimerKind = iota
	TimerAsk               // 允许弹窗 60 秒没人回答
	TimerBanner            // 提示条 2 秒没回报
	TimerGrant             // 放行码 60 秒没用
	TimerGrace             // 重连宽限 60 秒到
	TimerKick              // 推流进程 5 秒没回报 Kicked
	TimerRestore           // 例外结束后提示条没在限时内补出（解锁 1 秒、刚登录 3 秒，D-16）
)

// Timer 是一个计时器。到点时原样放进 TimerFired 交回来；Gen 对不上的会被忽略，所以不用取消旧的。
// TimerRestore 有自己的一套 Gen：它和放行码、宽限计时器同时在跑，不能互相作废。
type Timer struct {
	Kind TimerKind
	Gen  uint64
	At   time.Time
}

// Effect 是 Machine.Handle 要调用方做的一件事。
type Effect interface{ effect() }

// Queued：请求已排队，第 Position 个（1 起）。peer 包据此周期发 Waiting。
type Queued struct {
	To       RequestID
	Position int
}

// Allowed：放行，把放行码发给控制端（peer.Allowed）。
type Allowed struct {
	To    RequestID
	Grant GrantToken
}

// Refused：没放行（peer.Refused），这次请求结束。
type Refused struct {
	To     RequestID
	Code   string // src/protocol/errors.md
	Detail string // BUSY 时是控制者显示名
}

// Ended：会话结束（peer.Ended），RequestControl 流的最后一条。Code 为空表示控制端自己结束的。
type Ended struct {
	To   RequestID
	Code string
}

// AskQueue：允许弹窗的队列变了，推给后台模式（ipc.HostEvent.ask_queue）。
type AskQueue struct{ Asks []Request }

// ShowBanner：让后台模式显示提示条，显示后它带着 Seq 回报 BannerShown。同一 ID 再来一次是更新内容（进出重连宽限）
// 或例外结束后补出；只有 Seq 变了的那次状态机才在等回报。
type ShowBanner struct {
	ID           RequestID
	Seq          uint32
	From         Requester
	Reconnecting bool // 宽限中：提示条加“（正在重连）”
}

// HideBanner：收起这次请求的提示条。
type HideBanner struct{ ID RequestID }

// Kick：让推流进程立刻断开这个客户端（hostctl.HostCommand.kick_client_cert_sha256），断开后它回报 Kicked。
type Kick struct{ FP CertFP }

// SwitchDisplay：让推流进程换采集的显示器（hostctl.HostCommand.switch_display_index）。没有这个动作时，
// 调用方给 peer.SwitchDisplay 回 NOT_IN_SESSION。
type SwitchDisplay struct{ Display uint32 }

// RestartHost：推流进程没按时回报 Kicked，重启它（交给 daemon 包）。旧进程退出后再交下一个事件。
type RestartHost struct{}

// Arm：定一个计时器。
type Arm struct{ Timer Timer }

// SetAlwaysAllow：改 trust.json 的 always_allow（R-006 第 3、5 条）。Name 是加入时的显示名（只用于界面），关闭时为空。
type SetAlwaysAllow struct {
	Person PersonID
	Name   string
	On     bool
}

// Record：会话建立了，写一条连接记录（history.jsonl；被拒、无人响应不记）。
type Record struct {
	ID   RequestID
	From Requester
	How  How
	At   time.Time
}

// AuthorizeReply：对 Authorize 的回答（hostctl.AuthorizeStreamReply）。
type AuthorizeReply struct {
	Allowed bool
	Code    string
	Display uint32
}

func (Queued) effect()         {}
func (Allowed) effect()        {}
func (Refused) effect()        {}
func (Ended) effect()          {}
func (AskQueue) effect()       {}
func (ShowBanner) effect()     {}
func (HideBanner) effect()     {}
func (Kick) effect()           {}
func (RestartHost) effect()    {}
func (SwitchDisplay) effect()  {}
func (Arm) effect()            {}
func (SetAlwaysAllow) effect() {}
func (Record) effect()         {}
func (AuthorizeReply) effect() {}
