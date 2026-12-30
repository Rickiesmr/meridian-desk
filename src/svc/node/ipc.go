// 主界面（窗口和后台模式）↔ 组网服务的本机接口服务端（ipc.proto，R-002、R-004、R-005、R-012）。
package node

import (
	"context"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/guard"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

// ipcServer 是给主界面（窗口和后台模式）的本机接口（ipc.proto）。K-01 只接最薄一条路要用的几个，其余回未实现。
// 后台模式的订阅、提示条回报、允许弹窗的回答只认当前控制台会话里的主界面（node/local.go，K-05）；
// 危险操作的前提（U-7）和被非本人控制时的跳板限制（U-10）在 node/share.go（K-06）。
type ipcServer struct {
	ipcpb.UnimplementedMeridianDeskServer
	n *Node
}

func (s *ipcServer) account() *ipcpb.Account {
	st := s.n.o.Net.State()
	official := s.n.official.Load()
	tun, _ := s.n.proxyTun.Load().(string)
	if !st.LoggedIn {
		return &ipcpb.Account{OfficialClientRunning: official, ProxyTun: tun, Starting: st.Starting}
	}
	a := &ipcpb.Account{LoggedIn: true, DisplayName: st.Self.UserName, LoginName: st.LoginName, Address: st.Self.Addr,
		OfficialClientRunning: official, ProxyTun: tun}
	if !st.KeyExpiry.IsZero() {
		a.KeyExpiry = st.KeyExpiry.UTC().Format(time.RFC3339)
	}
	return a
}

func (n *Node) pushAccount() {
	a := (&ipcServer{n: n}).account()
	n.mu.Lock()
	n.acctSubs.send(a)
	n.mu.Unlock()
}

func (s *ipcServer) WatchAccount(_ *ipcpb.Empty, stream grpc.ServerStreamingServer[ipcpb.Account]) error {
	n := s.n
	n.mu.Lock()
	id, ch := n.acctSubs.add()
	n.mu.Unlock()
	ch <- s.account()
	defer func() { n.mu.Lock(); n.acctSubs.remove(id); n.mu.Unlock() }()
	return pump(stream.Context(), ch, stream.Send)
}

func (s *ipcServer) Login(ctx context.Context, _ *ipcpb.Empty) (*ipcpb.LoginReply, error) {
	url, err := s.n.o.Net.Login(ctx)
	if err != nil {
		return nil, err
	}
	return &ipcpb.LoginReply{AuthUrl: url}, nil
}

// Logout 见 ipc.proto（R-042）。危险操作（单向门 U-7）：只接受控制台用户，本机被控期间回 IN_SESSION——
// 远程控制者不能借被控电脑的界面把它从组网里踢下线（踢下线后主人自己也连不回来）。
func (s *ipcServer) Logout(ctx context.Context, _ *ipcpb.Empty) (*ipcpb.Result, error) {
	if code := s.n.danger(ctx); code != "" {
		return &ipcpb.Result{Code: code}, nil
	}
	if err := s.n.o.Net.Logout(ctx); err != nil {
		s.n.o.Log.Warn("退出组网登录失败", "err", err)
		return &ipcpb.Result{Code: "LOGOUT_FAILED"}, nil
	}
	s.n.o.Log.Info("已退出组网登录")
	return &ipcpb.Result{}, nil
}

func (s *ipcServer) WatchDevices(_ *ipcpb.Empty, stream grpc.ServerStreamingServer[ipcpb.DeviceList]) error {
	n := s.n
	n.mu.Lock()
	id, ch := n.devSubs.add()
	n.mu.Unlock()
	ch <- n.deviceList()
	defer func() { n.mu.Lock(); n.devSubs.remove(id); n.mu.Unlock() }()
	return pump(stream.Context(), ch, stream.Send)
}

// GetSettings 给设置页：开关和权限清单（R-003、R-016）。设置页开着时每 2 秒读一次，授权后不用重启软件就能看到变化。
func (s *ipcServer) GetSettings(context.Context, *ipcpb.Empty) (*ipcpb.Settings, error) {
	n := s.n
	n.mu.Lock()
	cur := n.settings
	n.mu.Unlock()
	sys := n.guard.Snapshot()
	out := &ipcpb.Settings{AllowControl: cur.AllowControl, FallbackDesktop: cur.FallbackDesktop, NoSleepOnPower: cur.NoSleepOnPower,
		PauseAirdrop: cur.PauseAirDrop, FallbackSupported: guard.FallbackSupported(sys.Edition), Paired: n.pairedList()}
	n.mu.Lock()
	out.PinAsks = n.pinAsksLocked()
	n.mu.Unlock()
	out.HostProblem = n.hostProblem()
	for _, p := range sys.Permissions(n.o.OS) {
		out.Permissions = append(out.Permissions, &ipcpb.Permission{Name: p.Name, Granted: p.Granted})
	}
	return out, nil
}

// UpdateSettings 改开关（只读字段忽略），存盘后立刻生效：通知准入状态机、调整防睡眠和防火墙、推状态。
// 同时也是“去授权”对防火墙的重试（Win 的防火墙由这里重建）。打开「允许被控」「兜底远程桌面」是危险操作（单向门 U-7，
// node/share.go danger）：别的会话里的用户、正在远程控制本机的人都不能把门打开；关闭任何人都能做（只会缩小权限）。
func (s *ipcServer) UpdateSettings(ctx context.Context, r *ipcpb.Settings) (*ipcpb.Result, error) {
	n := s.n
	n.mu.Lock()
	opens := (r.AllowControl && !n.settings.AllowControl) || (r.FallbackDesktop && !n.settings.FallbackDesktop)
	n.mu.Unlock()
	if opens {
		if code := n.danger(ctx); code != "" {
			return &ipcpb.Result{Code: code}, nil
		}
	}
	n.mu.Lock()
	old := n.settings
	next := old
	next.AllowControl, next.FallbackDesktop, next.NoSleepOnPower = r.AllowControl, r.FallbackDesktop, r.NoSleepOnPower
	next.PauseAirDrop = r.PauseAirdrop
	if next != old {
		if err := n.o.SaveSettings(next); err != nil {
			n.mu.Unlock()
			n.o.Log.Error("保存设置出错", "err", err)
			return &ipcpb.Result{Code: "INTERNAL"}, nil
		}
		n.settings = next
	}
	n.mu.Unlock()
	n.o.Log.Info("设置已改", "allow_control", next.AllowControl, "no_sleep_on_power", next.NoSleepOnPower,
		"fallback_desktop", next.FallbackDesktop, "pause_airdrop", next.PauseAirDrop)
	n.sessionsChanged() // 正在远程时改「远程时暂停隔空投送」，马上生效
	if next.AllowControl != old.AllowControl {
		n.handle(admission.AllowControlChanged{On: next.AllowControl, Now: n.o.Clock.Now()})
	}
	n.SystemChanged()
	return &ipcpb.Result{}, nil
}

// Connect 控制一台电脑：转成对方的 peer.RequestControl，把对方的回复原样转给主界面（design.md 第 1～3 条）。
func (s *ipcServer) Connect(req *ipcpb.ConnectRequest, stream grpc.ServerStreamingServer[ipcpb.ConnectUpdate]) error {
	n := s.n
	if req.DirectCode != "" {
		return n.connectDirect(req, stream) // 用连接码连（R-036，node/direct.go）
	}
	p, ok := n.peerByDevice(req.DeviceId)
	refuse := func(code, detail string) error {
		return stream.Send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_Refused{Refused: &ipcpb.Result{Code: code, Detail: detail}}})
	}
	if !ok {
		return refuse("UNAVAILABLE", "")
	}
	if n.hijacked() {
		return refuse("IN_SESSION", "") // 本机正被非本人控制，不能当跳板（单向门 U-10）
	}
	if n.controlledFrom(p.node.Addr) {
		return refuse("MUTUAL_CONTROL", "") // 它正在控制本机（node/mutual.go）
	}
	// 版本过旧时界面上的连接按钮本来就灰着（R-017）；这里再挡一次，两边协议不兼容就不发请求
	if p.minApp != "" || p.upgradeSelf {
		return refuse("VERSION_TOO_OLD", p.minApp)
	}
	if rid, g, cur := n.sessionTo(p.node.Addr); cur != nil {
		return n.rejoin(stream, rid, g, cur)
	}
	rid := randomID()
	o := &outgoing{addr: p.node.Addr, clip: make(chan *ipcpb.ClipboardText, 4), file: make(chan *ipcpb.FileChunk), want: make(chan *ipcpb.FileRequest, 8), peerList: make(chan *ipcpb.FileOffers, 1), playing: true, poke: make(chan struct{}, 1),
		done: make(chan struct{})}
	n.mu.Lock()
	n.outgoing[rid] = o
	n.mu.Unlock()
	defer n.dropOutgoing(rid, o)
	// 对方的回复、对方推来的剪贴板（peer.PushClipboard 收下后放进 o.clip）都从这条流交给主界面；放行后断网由 follow 重连（R-018）
	return n.follow(stream, rid, o, &peerpb.ControlRequest{
		RequestId: rid, DisplayIndex: req.DisplayIndex, StreamClientCertSha256: req.StreamClientCertSha256})
}

// dropOutgoing 收掉本机发起的一次请求（Connect 流结束时调）。
func (n *Node) dropOutgoing(rid string, o *outgoing) {
	n.mu.Lock()
	delete(n.outgoing, rid)
	o.closeFiles()
	n.mu.Unlock()
	n.sessionsChanged()
	close(o.done)
}

// sessionTo 找本机发起、已经放行、还没断开的到 addr 的会话。
func (n *Node) sessionTo(addr string) (string, *ipcpb.Grant, *outgoing) {
	n.mu.Lock()
	defer n.mu.Unlock()
	for rid, o := range n.outgoing {
		if o.addr == addr && o.granted && !o.quit && o.grant != nil {
			return rid, o.grant, o
		}
	}
	return "", nil, nil
}

// rejoin 是「请求控制和放行」第 0 条：已经在控制这台电脑时再点连接，不发新请求（对方会回“正在被 我 控制”），
// 原样回那次会话的放行（同一请求编号），主界面据此把已有的串流窗口提到前面。这条流一直开到那次会话结束，
// 最后也收到同样的 Ended，所以两次点连接的界面都知道会话结束了（T-R014-1 连续两次连接同一台电脑）。
func (n *Node) rejoin(stream grpc.ServerStreamingServer[ipcpb.ConnectUpdate], rid string, g *ipcpb.Grant, cur *outgoing) error {
	if err := stream.Send(&ipcpb.ConnectUpdate{RequestId: rid, Update: &ipcpb.ConnectUpdate_Grant{Grant: g}}); err != nil {
		return err
	}
	select {
	case <-stream.Context().Done():
		return nil
	case <-cur.done:
	}
	n.mu.Lock()
	end := cur.end
	n.mu.Unlock()
	if end == nil {
		end = &ipcpb.Result{}
	}
	return stream.Send(&ipcpb.ConnectUpdate{RequestId: rid, Update: &ipcpb.ConnectUpdate_Ended{Ended: end}})
}

// RestartService 见 ipc.proto（托盘菜单「重启」）。只认控制台会话里的后台模式：别的程序不能让这台电脑断网、断开远控。
// 先回成功再退出，后台模式据此自己退出，等新组网服务起来后照常被拉起（ensureAgent）。
func (s *ipcServer) RestartService(ctx context.Context, r *ipcpb.RestartRequest) (*ipcpb.Result, error) {
	n := s.n
	if !n.consoleAgent(ctx) {
		n.o.Log.Warn("重启组网服务被拒：不是控制台会话里的后台模式", "caller", callerInfo(ctx))
		return &ipcpb.Result{Code: "PERMISSION_DENIED"}, nil
	}
	if n.o.Restart == nil {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	n.o.Log.Info("托盘菜单要求重启组网服务", "reopen_ui", r.ReopenUi)
	time.AfterFunc(500*time.Millisecond, func() { n.o.Restart(r.ReopenUi) }) // 让回复先送到
	return &ipcpb.Result{}, nil
}

// Recheck 是设备检查器里的“重新检测”（R-008）：对那台电脑做一次组网 ping，10 秒内把新的连接方式推到设备列表。
func (s *ipcServer) Recheck(ctx context.Context, r *ipcpb.DeviceRef) (*ipcpb.Result, error) {
	return &ipcpb.Result{Code: s.n.recheck(ctx, r.Id)}, nil
}

// RemoteRestart 是检查器上的“远程重启服务”（R-009）：转给那台电脑的 peer.RemoteRestart，身份由对方按用户编号判。
// 本机正被非本人控制时回 IN_SESSION（跳板限制，单向门 U-10）。
func (s *ipcServer) RemoteRestart(ctx context.Context, r *ipcpb.DeviceRef) (*ipcpb.Result, error) {
	if s.n.hijacked() {
		return &ipcpb.Result{Code: "IN_SESSION"}, nil
	}
	p, ok := s.n.peerByDevice(r.Id)
	if !ok {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	conn, err := s.n.dialPeer(p.node.Addr)
	if err != nil {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	defer conn.Close()
	ack, err := peerpb.NewPeerClient(conn).RemoteRestart(ctx, &peerpb.RemoteRestartRequest{RequestId: randomID(), Whole: true})
	if err != nil {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	return &ipcpb.Result{Code: ack.Code}, nil
}

// Cancel 取消还在等对方允许的请求：转给对端的 CancelRequest（对端只认发起这次请求的那台，peer.go sameCaller）。
func (s *ipcServer) Cancel(ctx context.Context, r *ipcpb.RequestRef) (*ipcpb.Result, error) {
	return s.n.forward(r.RequestId, func(c peerpb.PeerClient) (*peerpb.Ack, error) {
		return c.CancelRequest(ctx, &peerpb.CancelRequestMessage{RequestId: r.RequestId})
	})
}

// Disconnect 控制端主动结束会话（关串流窗口、握手失败）：转给对端的 EndSession。
// 不这样做的话对端按掉线处理，留 60 秒重连宽限，提示条一直挂着。
func (s *ipcServer) Disconnect(ctx context.Context, r *ipcpb.RequestRef) (*ipcpb.Result, error) {
	n := s.n
	n.mu.Lock()
	o, mine := n.outgoing[r.RequestId]
	if mine {
		o.quit = true // 正在重连时也不再连了
		defer o.wake()
	}
	n.mu.Unlock()
	res, err := n.forward(r.RequestId, func(c peerpb.PeerClient) (*peerpb.Ack, error) {
		return c.EndSession(ctx, &peerpb.EndSessionRequest{RequestId: r.RequestId})
	})
	if mine && err == nil && res.Code == "UNAVAILABLE" {
		// 断网重连中对方连不上：这边照样结束；对方推流断开后的宽限（60 秒）到点会自己收起提示条（R-018）
		n.o.Log.Info("断开时对方连不上，就地结束", "request", r.RequestId)
		return &ipcpb.Result{}, nil
	}
	return res, err
}

// forward 把对一次请求的操作转给发起时连的那台电脑；请求的 Connect 流已经结束时回 NOT_IN_SESSION。
func (n *Node) forward(rid string, call func(peerpb.PeerClient) (*peerpb.Ack, error)) (*ipcpb.Result, error) {
	n.mu.Lock()
	o, ok := n.outgoing[rid]
	n.mu.Unlock()
	if !ok {
		return &ipcpb.Result{Code: "NOT_IN_SESSION"}, nil
	}
	conn, err := n.dialPeer(o.addr)
	if err != nil {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	defer conn.Close()
	ack, err := call(peerpb.NewPeerClient(conn))
	if err != nil {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	return &ipcpb.Result{Code: ack.Code}, nil
}

// WatchHost 给后台模式推提示条和允许弹窗。订阅时先补发当前的，后台模式重启后不会漏掉。
// 只给当前控制台会话里的主界面：别的会话里的后台模式画的提示条电脑前的人看不到，不能算数（「提示条判定规则」第 2 条）。
func (s *ipcServer) WatchHost(_ *ipcpb.Empty, stream grpc.ServerStreamingServer[ipcpb.HostEvent]) error {
	n := s.n
	if !n.consoleAgent(stream.Context()) {
		n.o.Log.Warn("拒绝订阅被控事件：调用方不是当前控制台会话里登记的主界面", "caller", callerInfo(stream.Context()))
		return status.Error(codes.PermissionDenied, "只接受当前控制台会话里的一体远控后台模式")
	}
	n.mu.Lock()
	n.agents++
	id, ch := n.hostSubs.add()
	if n.asks != nil {
		ch <- &ipcpb.HostEvent{Event: &ipcpb.HostEvent_AskQueue{AskQueue: n.asks}}
	}
	if n.banner != nil {
		ch <- &ipcpb.HostEvent{Event: &ipcpb.HostEvent_ShowBanner{ShowBanner: n.banner}}
	}
	if n.offers != nil { // 后台模式重启了也还能看到控制端放上来的文件（R-035）
		ch <- &ipcpb.HostEvent{Event: &ipcpb.HostEvent_FileOffers{FileOffers: n.offers}}
	}
	for _, a := range n.pinAsksLocked() { // 后台模式重启了也还要提示主人去输 PIN
		ch <- &ipcpb.HostEvent{Event: &ipcpb.HostEvent_PinRequested{PinRequested: a}}
	}
	n.mu.Unlock()
	if n.o.HostFollowsAgent {
		n.syncHost() // 后台模式回来了：之前因为它退出而停的推流进程重新守护
	}
	defer func() {
		n.mu.Lock()
		n.hostSubs.remove(id)
		n.agents--
		gone := n.agents == 0
		n.mu.Unlock()
		if gone {
			now := n.o.Clock.Now()
			n.handle(admission.AgentLost{Now: now}) // 后台模式没了，提示条也就没了（单向门 U-4）
			if n.o.HostFollowsAgent {
				n.mu.Lock()
				n.agentsGone = now
				n.mu.Unlock()
				n.o.Clock.At(now.Add(agentGoneGrace), n.syncHost) // 到时还没回来就停推流进程（syncHost 自己再判断一次）
			}
		}
	}()
	return pump(stream.Context(), ch, stream.Send)
}

// ReportBannerShown 后台模式回报提示条已显示（带回 request_id 和 show_seq，状态机只认它正在等的那一次）。
func (s *ipcServer) ReportBannerShown(ctx context.Context, r *ipcpb.BannerShownReport) (*ipcpb.Result, error) {
	if !s.n.consoleAgent(ctx) {
		s.n.o.Log.Warn("忽略提示条回报：调用方不是当前控制台会话里登记的主界面", "caller", callerInfo(ctx))
		return &ipcpb.Result{Code: "PERMISSION_DENIED"}, nil // 不合格的回报忽略（ipc.proto）
	}
	s.n.handle(admission.BannerShown{ID: admission.RequestID(r.RequestId), Seq: r.ShowSeq, Now: s.n.o.Clock.Now()})
	return &ipcpb.Result{}, nil
}

// AnswerRequest 电脑前的人回答允许弹窗。危险操作：只接受当前控制台会话里的主界面（ipc.proto，单向门 U-7）。
func (s *ipcServer) AnswerRequest(ctx context.Context, r *ipcpb.AnswerRequestMessage) (*ipcpb.Result, error) {
	if code := s.n.danger(ctx); code != "" {
		return &ipcpb.Result{Code: code}, nil
	}
	s.n.handle(admission.Answered{ID: admission.RequestID(r.RequestId), Allow: r.Allow, Always: r.Always, Now: s.n.o.Clock.Now()})
	return &ipcpb.Result{}, nil
}

func (s *ipcServer) EndHostedSession(context.Context, *ipcpb.Empty) (*ipcpb.Result, error) {
	s.n.handle(admission.HostEnded{Now: s.n.o.Clock.Now()})
	return &ipcpb.Result{}, nil
}
