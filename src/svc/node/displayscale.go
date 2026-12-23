// 远程调被控电脑的显示缩放（R-044）：控制端主界面 → 本机组网服务 → 被控端组网服务 → 推流进程，做完原路回结果；
// 以及被控端的显示器变了（改了缩放、分辨率，插拔）怎么让控制端看到。
// 改回原来那档由推流进程自己管（hostctl.proto SetDisplayScale）：它知道原来是哪档，组网服务崩了它也还在。
//
// 和切换显示器（node/session.go）不同：切换只管发，缩放要等推流进程回报——系统可能不接受，界面不能假定改成了。
package node

import (
	"context"
	"slices"
	"time"

	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"
	"google.golang.org/protobuf/proto"

	"meridiandesk/svc/protocol/hostctlpb"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
	"meridiandesk/svc/timing"
)

// scaleSince 是第一个能被远程调缩放的版本，对方更旧时界面提示要升级到它。
const scaleSince = "0.1.50"

// scaleAsk 是一次改缩放，从指令交给推流进程到有结果。
type scaleAsk struct {
	done  chan struct{} // 有了结果时关闭
	code  string        // 结果的错误码，成功为空；done 关闭以后才能读
	ended bool          // 已经有结果：推流进程迟到的回报不再改它。由 Node.mu 保护
}

// ---- 控制端 ----

// SetDisplayScale 见 ipc.proto。只收本机发起、对方已经放行的那次会话；等对方做完才返回。
func (s *ipcServer) SetDisplayScale(ctx context.Context, r *ipcpb.SetDisplayScaleRequest) (*ipcpb.Result, error) {
	n := s.n
	n.mu.Lock()
	o, ok := n.outgoing[r.RequestId]
	if !ok || !o.granted || o.quit {
		n.mu.Unlock()
		return &ipcpb.Result{Code: "NOT_IN_SESSION"}, nil
	}
	addr := o.addr
	n.mu.Unlock()
	conn, err := n.dialPeer(addr)
	if err != nil {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	defer conn.Close()
	// 比被控端等推流进程的时间多留 5 秒给拨号和来回：同时到点的话，对方说得出的原因会被这边的超时盖掉
	ctx, cancel := context.WithTimeout(ctx, timing.DisplayScaleReply+5*time.Second)
	defer cancel()
	ack, err := peerpb.NewPeerClient(conn).SetDisplayScale(ctx, &peerpb.SetDisplayScaleRequest{RequestId: randomID(),
		DisplayIndex: r.DisplayIndex, SessionRequestId: r.RequestId, Scale: &peerpb.DisplayScale{Percent: r.Scale.GetPercent(),
			LooksLikeWidth: r.Scale.GetLooksLikeWidth(), LooksLikeHeight: r.Scale.GetLooksLikeHeight()}})
	switch {
	case status.Code(err) == codes.Unimplemented:
		return &ipcpb.Result{Code: "VERSION_TOO_OLD", Detail: scaleSince}, nil
	case err != nil:
		n.o.Log.Info("改对方的显示缩放没有回音", "request", r.RequestId, "err", err)
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	n.o.Log.Info("改对方的显示缩放", "request", r.RequestId, "display", r.DisplayIndex, "scale", r.Scale, "code", ack.Code)
	return &ipcpb.Result{Code: ack.Code}, nil
}

// ---- 被控端 ----

// SetDisplayScale 见 peer.proto。只接受当前会话的控制端；没有这块屏幕、没有这一档、推流进程不在，当场回，不发指令。
func (s *peerServer) SetDisplayScale(ctx context.Context, r *peerpb.SetDisplayScaleRequest) (*peerpb.Ack, error) {
	addr, _, err := s.caller(ctx)
	if err != nil {
		return nil, err
	}
	ask, code := s.n.askScale(addr, r)
	if code != "" {
		return &peerpb.Ack{Code: code}, nil
	}
	select {
	case <-ask.done:
		return &peerpb.Ack{Code: ask.code}, nil
	case <-ctx.Done():
		return nil, ctx.Err()
	}
}

// askScale 核对一次改缩放的请求，把它交给推流进程，返回等结果用的 scaleAsk；不做时返回错误码。
// 同一编号重复送达时返回第一次的那个，不再发指令。
//
// 会话按准入状态机里的会话编号和控制端地址认（同 OfferFiles），不像切换显示器那样要求 RequestControl 流此刻开着：
// 那条流断了重连的几秒里会话还在，不该回“没有进行中的会话”。
func (n *Node) askScale(addr string, r *peerpb.SetDisplayScaleRequest) (*scaleAsk, string) {
	n.mu.Lock()
	defer n.mu.Unlock()
	cur, ok := n.adm.Session()
	if !ok || string(cur.Addr) != addr || string(cur.ID) != r.SessionRequestId {
		return nil, "NOT_IN_SESSION"
	}
	if a := n.scales[r.RequestId]; a != nil {
		return a, ""
	}
	i := slices.IndexFunc(n.displays, func(d *hostctlpb.Display) bool { return d.Index == r.DisplayIndex })
	if i < 0 {
		return nil, "NO_DISPLAY"
	}
	steps := n.displays[i].ScaleSteps
	k := slices.IndexFunc(steps, func(s *hostctlpb.DisplayScale) bool {
		return r.Scale != nil && s.Percent == r.Scale.Percent && s.LooksLikeWidth == r.Scale.LooksLikeWidth &&
			s.LooksLikeHeight == r.Scale.LooksLikeHeight
	})
	if k < 0 {
		return nil, "SCALE_UNSUPPORTED"
	}
	if len(n.cmdSubs.m) == 0 {
		return nil, "UNAVAILABLE" // 推流进程不在：不让人干等 10 秒
	}
	a := &scaleAsk{done: make(chan struct{})}
	n.scales[r.RequestId] = a
	n.o.Clock.At(n.o.Clock.Now().Add(timing.DisplayScaleReply), func() {
		n.mu.Lock()
		defer n.mu.Unlock()
		if !a.ended {
			n.o.Log.Warn("推流进程没回报改缩放的结果", "request", r.RequestId)
			n.endScaleLocked(r.RequestId, "UNAVAILABLE")
		}
	})
	n.cmdSubs.send(&hostctlpb.HostCommand{Command: &hostctlpb.HostCommand_SetDisplayScale{SetDisplayScale: &hostctlpb.SetDisplayScale{
		RequestId: r.RequestId, DisplayIndex: r.DisplayIndex, Scale: steps[k]}}})
	return a, ""
}

// endScaleLocked 记下一次改缩放的结果，叫醒等着的调用方。已经有结果的、不认识的编号不管。调用方持有 mu。
func (n *Node) endScaleLocked(id, code string) {
	if a := n.scales[id]; a != nil && !a.ended {
		a.ended, a.code = true, code
		close(a.done)
	}
}

// DisplayScaleFinished 见 hostctl.proto。不管成败、有没有人在等，都按推流进程读回的真实样子更新那块屏幕。
func (s *hostServer) DisplayScaleFinished(_ context.Context, r *hostctlpb.DisplayScaleResult) (*hostctlpb.Empty, error) {
	n := s.n
	n.mu.Lock()
	displays := slices.Clone(n.displays)
	for i, d := range displays {
		if r.Display != nil && d.Index == r.Display.Index {
			displays[i] = r.Display
		}
	}
	changed := n.setDisplaysLocked(displays)
	n.endScaleLocked(r.RequestId, r.Code)
	n.mu.Unlock()
	n.o.Log.Info("推流进程改过显示缩放", "request", r.RequestId, "scale", r.Display.GetScale(), "code", r.Code)
	if changed {
		n.pushStatus()
	}
	return &hostctlpb.Empty{}, nil
}

// setDisplaysLocked 换上新的显示器清单，返回变了没有；变了且有会话时整份推给那次会话的控制端。调用方持有 mu，之后自己推状态。
// 会话的这条流是公网直连的控制端知道被控端显示器的唯一途径（它订不了 WatchStatus，R-036）；组网里的控制端也用它：
// 设备列表是另一条订阅，和这次会话没有先后保证。
func (n *Node) setDisplaysLocked(displays []*hostctlpb.Display) bool {
	if slices.EqualFunc(n.displays, displays, func(a, b *hostctlpb.Display) bool { return proto.Equal(a, b) }) {
		return false
	}
	n.displays = displays
	if cur, ok := n.adm.Session(); ok {
		n.sendControl(cur.ID, n.displaysUpdateLocked(), false)
	}
	return true
}

// displaysUpdateLocked 是推给控制端的整份显示器清单。调用方持有 mu。
func (n *Node) displaysUpdateLocked() *peerpb.ControlUpdate {
	return &peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Displays{Displays: &peerpb.DisplayList{Displays: n.displaysLocked()}}}
}

// ---- 三份协议之间换消息 ----
// 每份协议各有一份 Display、DisplayScale（互不引用，各自演进），字段要一个一个抄：加字段时这里漏了，那个字段就悄悄没了。

func peerScale(s *hostctlpb.DisplayScale) *peerpb.DisplayScale {
	if s == nil {
		return nil // 读不出是哪一档：保持“没有”，不变成 0%
	}
	return &peerpb.DisplayScale{Percent: s.Percent, LooksLikeWidth: s.LooksLikeWidth, LooksLikeHeight: s.LooksLikeHeight}
}

func uiScale(s *peerpb.DisplayScale) *ipcpb.DisplayScale {
	if s == nil {
		return nil
	}
	return &ipcpb.DisplayScale{Percent: s.Percent, LooksLikeWidth: s.LooksLikeWidth, LooksLikeHeight: s.LooksLikeHeight}
}

// uiDisplays 把对方报的显示器换成给主界面的。
func uiDisplays(ds []*peerpb.Display) []*ipcpb.Display {
	var out []*ipcpb.Display
	for _, d := range ds {
		x := &ipcpb.Display{Index: d.Index, Primary: d.Primary, Name: d.Name, Width: d.Width, Height: d.Height,
			Scale: uiScale(d.Scale), RecommendedScale: uiScale(d.RecommendedScale)}
		for _, s := range d.ScaleSteps {
			x.ScaleSteps = append(x.ScaleSteps, uiScale(s))
		}
		out = append(out, x)
	}
	return out
}
