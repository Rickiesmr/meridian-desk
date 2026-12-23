// 断网重连（R-018，design.md「断网重连」，K-09）。
//
// 控制端：一次会话的状态由组网服务拥有（design.md「控制端一次会话的状态」）。放行之后，到对方的 RequestControl 流断了
// （心跳没回、对方离线、换网络），或者串流窗口回报画面断了（ipc.ReportStream），都进“正在重连”：
// 每 timing.ReconnectRetry、组网状态一变就用同一请求编号重开 RequestControl（resume），接回后告诉主界面对方又连得上了，
// 主界面马上重开流；两样都好了就是“已恢复”。从断开起 timing.ReconnectGrace 内恢复不了，回 ended RECONNECT_TIMEOUT。
// 被控端那边推流断开只开始同样长的宽限（admission），再开流不用放行码（design.md「请求控制和放行」第 5 条），
// 所以两边各自计时、结果一致；被控端先结束时，接回的流里第一条就是 Ended。
//
// 被控端：resumeControl 把重开的流接到还在的会话上；会话已经结束就回结束原因（endedLog）。
package node

import (
	"context"
	"io"
	"math"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/protobuf/proto"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
	"meridiandesk/svc/timing"
)

// ---- 被控端 ----

// resumeControl 是 RequestControl 带 resume：控制端断网后接回已有的会话。
// 只认会话还在（会话中、宽限、收尾中）、请求编号和控制端组网地址都对得上的；对不上就回 Ended（结束原因）。
// 旧流还没发现断了（心跳还没超时）时，换成新流：之后的 Ended 发给新流。
func (n *Node) resumeControl(id admission.RequestID, addr string, stream grpc.ServerStreamingServer[peerpb.ControlUpdate]) error {
	n.mu.Lock()
	cur, ok := n.adm.Attached()
	if !ok || cur.ID != id || string(cur.Addr) != addr {
		code := n.ended.code(id)
		n.mu.Unlock()
		return stream.Send(&peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Ended{Ended: &peerpb.Ended{Code: code}}})
	}
	if old, ok := n.controls[id]; ok {
		close(old.ch) // 旧流的 pump 随之结束；发控制消息都持有 mu，这里关不会和发送撞上
	}
	ch := make(chan *peerpb.ControlUpdate, 16)
	ch <- &peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Resumed{Resumed: &peerpb.Resumed{}}}
	ch <- n.displaysUpdateLocked() // 断着的时候显示器变过的话，那次推送没人收到（R-044）
	n.controls[id] = &control{ch: ch, addr: addr}
	n.mu.Unlock()
	n.o.Log.Info("控制端接回会话", "request", string(id))
	defer func() {
		n.mu.Lock()
		if c, ok := n.controls[id]; ok && c.ch == ch {
			delete(n.controls, id)
		}
		n.mu.Unlock()
	}()
	return pump(stream.Context(), ch, stream.Send)
}

// endedLog 记最近结束的几次会话的原因。控制端断网期间会话结束了（宽限到点、提示条上点了断开），Ended 没人收，
// 等它接回时再告诉它。只留最近 endedKeep 条：一台电脑同时只有一个会话，够用。
type endedLog struct {
	ids   []admission.RequestID
	codes map[admission.RequestID]string
}

const endedKeep = 16

func (l *endedLog) add(id admission.RequestID, code string) {
	if l.codes == nil {
		l.codes = map[admission.RequestID]string{}
	}
	if _, ok := l.codes[id]; !ok {
		l.ids = append(l.ids, id)
	}
	l.codes[id] = code
	if len(l.ids) > endedKeep {
		delete(l.codes, l.ids[0])
		l.ids = l.ids[1:]
	}
}

// code 返回这次会话的结束原因；记不得（太久以前、被控端重启过）时按重连超时说。控制端自己结束的原因是空。
func (l *endedLog) code(id admission.RequestID) string {
	if c, ok := l.codes[id]; ok {
		return c
	}
	return "RECONNECT_TIMEOUT"
}

// ---- 控制端 ----

// ReportStream 是串流窗口回报画面断了 / 又有了。
func (s *ipcServer) ReportStream(_ context.Context, r *ipcpb.StreamReport) (*ipcpb.Result, error) {
	n := s.n
	n.mu.Lock()
	o, ok := n.outgoing[r.RequestId]
	if ok {
		o.playing = r.Playing
	}
	n.mu.Unlock()
	if !ok {
		return &ipcpb.Result{Code: "NOT_IN_SESSION"}, nil
	}
	o.wake()
	return &ipcpb.Result{}, nil
}

// wake 叫醒这次请求的 follow（画面状态变了、主界面点了断开）。
func (o *outgoing) wake() {
	select {
	case o.poke <- struct{}{}:
	default:
	}
}

// peerEvent 是到对方的 RequestControl 流上发生的事：收到一条更新、流断了，或者一次重连拨号的结果。
type peerEvent struct {
	gen  int
	m    *peerpb.ControlUpdate
	err  error     // 流断了（io.EOF 是对方正常关流）或拨号失败
	dial bool      // 这是一次重连拨号的结果
	link *peerLink // 拨号成功时的新流
}

// peerLink 是到对方的一条 RequestControl 流。
type peerLink struct {
	conn   *grpc.ClientConn
	cancel context.CancelFunc
}

func (l *peerLink) close() {
	if l != nil {
		l.cancel()
		l.conn.Close()
	}
}

// openControl 连对方、开 RequestControl 流，收到的更新和断流都带上 gen 送进 events。
func (n *Node) openControl(ctx context.Context, addr string, req *peerpb.ControlRequest, gen int, events chan<- peerEvent) (*peerLink, error) {
	conn, err := n.dialPeer(addr)
	if err != nil {
		return nil, err
	}
	lctx, cancel := context.WithCancel(ctx)
	up, err := peerpb.NewPeerClient(conn).RequestControl(lctx, req)
	if err != nil {
		cancel()
		conn.Close()
		return nil, err
	}
	go func() {
		for {
			m, err := up.Recv()
			select {
			case events <- peerEvent{gen: gen, m: m, err: err}:
			case <-lctx.Done():
				return
			}
			if err != nil {
				return
			}
		}
	}()
	return &peerLink{conn: conn, cancel: cancel}, nil
}

// follower 是控制端一次请求从发出到结束（ipc.Connect 流的整个生命）。
type follower struct {
	n      *Node
	stream grpc.ServerStreamingServer[ipcpb.ConnectUpdate]
	rid    string
	o      *outgoing
	req    *peerpb.ControlRequest
	events chan peerEvent
	tick   chan struct{} // 时钟到点：该重试或该放弃了

	gen     int       // 当前那条流的代数；旧流的迟到消息按它丢掉
	link    *peerLink // 当前到对方的流；断了为 nil
	peerOK  bool      // 当前的流可用：第一次请求时一开就算，重连时要等对方回 Resumed
	dialing bool      // 有一次重连拨号还没结果
	granted bool      // 收到过放行：之后断了才重连，放行前断了就是请求失败
	lost    time.Time // 进入“正在重连”的时刻；零值表示没在重连
	next    time.Time // 上一次没连上，这之前不再拨（组网状态频繁变化时不至于连着拨）
	told    progress  // 最近一次告诉主界面的重连进度
}

// progress 是告诉过主界面的“正在重连”：一样就不再发（每件事后都会 check 一遍）。
type progress struct {
	sent bool
	peer bool
}

// follow 发出请求，把对方的回复转给主界面，放行后负责断网重连。返回时 Connect 流结束。
func (n *Node) follow(stream grpc.ServerStreamingServer[ipcpb.ConnectUpdate], rid string, o *outgoing, req *peerpb.ControlRequest) error {
	f := &follower{n: n, stream: stream, rid: rid, o: o, req: req, events: make(chan peerEvent), tick: make(chan struct{}, 1)}
	link, err := n.openControl(stream.Context(), o.addr, req, 0, f.events)
	if err != nil {
		return err
	}
	f.link, f.peerOK = link, true
	defer func() { f.link.close() }()
	return f.run()
}

func (f *follower) run() error {
	ctx := f.stream.Context()
	for {
		var changed <-chan struct{}
		if !f.lost.IsZero() {
			changed = f.n.o.Net.Changed() // 重连中：网络回来了就马上再试，不等下一次定时
		}
		select {
		case <-ctx.Done():
			return nil
		case c := <-f.o.clip:
			if err := f.send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_Clipboard{Clipboard: c}}); err != nil {
				return err
			}
			continue
		case c := <-f.o.file: // 被控端拖来的文件块（R-031）：交给主界面，它收下了 PushFileChunk 才回
			if err := f.send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_FileChunk{FileChunk: c}}); err != nil {
				return err
			}
			continue
		case w := <-f.o.want: // 被控端点了下载（R-035）：主界面按块用 SendFileChunk 发过去
			if err := f.send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_FileWanted{FileWanted: w}}); err != nil {
				return err
			}
			continue
		case l := <-f.o.peerList: // 被控端放上的文件清单（R-035 反方向）：主界面列进面板“从对方拿文件”
			if err := f.send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_PeerOffers{PeerOffers: l}}); err != nil {
				return err
			}
			continue
		case e := <-f.events:
			if e.gen != f.gen {
				e.link.close() // 旧的拨号结果、旧流的迟到消息
				continue
			}
			if done, err := f.onPeer(e); done || err != nil {
				return err
			}
		case <-f.o.poke:
		case <-changed:
			f.next = time.Time{} // 组网状态变了（多半是网络回来了）：不等退避，马上再拨
		case <-f.tick:
		}
		if done, err := f.check(); done || err != nil {
			return err
		}
	}
}

// onPeer 处理当前那条流上的一件事。done 为真时会话结束、Connect 流该关了。
func (f *follower) onPeer(e peerEvent) (done bool, err error) {
	switch {
	case e.dial:
		f.dialing = false
		if e.err != nil {
			f.backoff() // 还连不上：到点再试
		}
		f.link = e.link // 成功时等对方回 Resumed 才算接回
		return false, nil
	case e.err != nil:
		if !f.granted || f.quitting() {
			if e.err == io.EOF {
				return true, nil // 被拒以后对方关流
			}
			return true, e.err
		}
		f.n.o.Log.Info("到对方的会话连接断了，开始重连", "request", f.rid, "err", e.err.Error())
		f.link.close()
		f.link, f.peerOK, f.dialing = nil, false, false
		f.gen++ // 还在路上的拨号结果作废：它接的可能是刚断的这条
		if !f.lost.IsZero() {
			f.backoff() // 重连上又马上断了，别连着拨
		}
		return false, f.startLost()
	}
	out := &ipcpb.ConnectUpdate{}
	switch u := e.m.Update.(type) {
	case *peerpb.ControlUpdate_Waiting:
		out.Update = &ipcpb.ConnectUpdate_WaitingSecondsLeft{WaitingSecondsLeft: u.Waiting.SecondsLeft}
		out.QueuePosition = u.Waiting.QueuePosition
	case *peerpb.ControlUpdate_Allowed:
		f.setGranted(true)
		out.Update = &ipcpb.ConnectUpdate_Grant{Grant: &ipcpb.Grant{GrantToken: u.Allowed.GrantToken,
			StreamEndpoint: u.Allowed.StreamEndpoint, StreamServerCertPem: u.Allowed.StreamServerCertPem, HostName: u.Allowed.HostName,
			Displays: uiDisplays(u.Allowed.Displays)}}
	case *peerpb.ControlUpdate_Displays:
		if !f.granted {
			return false, nil // 对方按规矩放行以后才推；早来的不收（还没有放行可以更新）
		}
		out.Update = &ipcpb.ConnectUpdate_Displays{Displays: &ipcpb.DisplayList{Displays: uiDisplays(u.Displays.Displays)}}
	case *peerpb.ControlUpdate_Refused:
		out.Update = &ipcpb.ConnectUpdate_Refused{Refused: &ipcpb.Result{Code: u.Refused.Code, Detail: u.Refused.Detail}}
	case *peerpb.ControlUpdate_Ended:
		f.setGranted(false) // 会话结束：之后对方推来的剪贴板不收
		return true, f.send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_Ended{Ended: &ipcpb.Result{Code: u.Ended.Code}}})
	case *peerpb.ControlUpdate_Resumed:
		f.peerOK = true
		f.n.o.Log.Info("接回了会话", "request", f.rid)
		return false, nil // 告不告诉主界面由 check 看画面定
	default:
		return false, nil
	}
	return false, f.send(out)
}

// check 在每件事之后看重连该怎么走：要不要进“正在重连”、该不该再拨、恢复了没有、到没到期限。
func (f *follower) check() (done bool, err error) {
	f.n.mu.Lock()
	playing, quit := f.o.playing, f.o.quit
	f.n.mu.Unlock()
	if quit {
		// 主界面点了断开（ipc.Disconnect 已转给对方）：不再重连。连着对方时等它回最后的 Ended（推流已踢掉），
		// 断着时对方收不到，就地结束；对方的重连宽限到点会自己收起提示条
		if f.peerOK {
			return false, nil
		}
		return true, f.send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_Ended{Ended: &ipcpb.Result{}}})
	}
	if !f.granted {
		return false, nil
	}
	if f.lost.IsZero() {
		if playing && f.peerOK {
			return false, nil
		}
		return false, f.startLost() // 串流窗口说画面断了，到对方的连接还好着
	}
	if !f.n.o.Clock.Now().Before(f.lost.Add(timing.ReconnectGrace)) {
		// 期限到了。对方那边推流断开后的宽限同样长，会自己结束会话、收起提示条；连得上时顺手告诉它
		f.n.o.Log.Info("重连超时，结束会话", "request", f.rid)
		if f.peerOK {
			ctx, cancel := context.WithTimeout(context.Background(), 3*time.Second)
			peerpb.NewPeerClient(f.link.conn).EndSession(ctx, &peerpb.EndSessionRequest{RequestId: f.rid})
			cancel()
		}
		f.setGranted(false)
		return true, f.send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_Ended{Ended: &ipcpb.Result{Code: "RECONNECT_TIMEOUT"}}})
	}
	if f.peerOK && playing {
		f.lost, f.told = time.Time{}, progress{}
		f.n.o.Log.Info("重连成功", "request", f.rid)
		return false, f.send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_Resumed{Resumed: &ipcpb.Empty{}}})
	}
	f.redialIfDue()
	return false, f.sendProgress()
}

// startLost 进入“正在重连”，开始计期限；已经在重连就只报一下进度。
func (f *follower) startLost() error {
	if f.lost.IsZero() {
		f.lost = f.n.o.Clock.Now()
		f.at(timing.ReconnectGrace)
	}
	f.redialIfDue()
	return f.sendProgress()
}

// backoff 记下这次没连上，timing.ReconnectRetry 之后再试。
func (f *follower) backoff() {
	f.next = f.n.o.Clock.Now().Add(timing.ReconnectRetry)
	f.at(timing.ReconnectRetry)
}

// redialIfDue 到对方的流断着、没在拨、也过了退避时间，就再拨一次。
func (f *follower) redialIfDue() {
	if f.link == nil && !f.dialing && !f.n.o.Clock.Now().Before(f.next) {
		f.redial()
	}
}

// redial 在协程里用同一请求编号重开 RequestControl（resume），结果作为 peerEvent 回来。
func (f *follower) redial() {
	f.gen++
	f.dialing = true
	gen, req := f.gen, &peerpb.ControlRequest{RequestId: f.rid, Resume: true,
		DisplayIndex: f.req.DisplayIndex, StreamClientCertSha256: f.req.StreamClientCertSha256}
	ctx := f.stream.Context()
	go func() {
		link, err := f.n.openControl(ctx, f.o.addr, req, gen, f.events)
		select {
		case f.events <- peerEvent{gen: gen, dial: true, link: link, err: err}:
		case <-ctx.Done():
			link.close()
		}
	}()
}

// at 让时钟 d 之后叫醒 run（重试、期限）。假时钟下到点的函数在推进时钟的协程里同步调用，所以只投递、不阻塞。
func (f *follower) at(d time.Duration) {
	f.n.o.Clock.At(f.n.o.Clock.Now().Add(d), func() {
		select {
		case f.tick <- struct{}{}:
		default:
		}
	})
}

// sendProgress 告诉主界面“正在重连”：刚进入时、对方又连得上时各一次。
func (f *follower) sendProgress() error {
	if f.told.sent && f.told.peer == f.peerOK {
		return nil
	}
	f.told = progress{sent: true, peer: f.peerOK}
	left := f.lost.Add(timing.ReconnectGrace).Sub(f.n.o.Clock.Now())
	return f.send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_Reconnecting{Reconnecting: &ipcpb.Reconnecting{
		SecondsLeft: uint32(math.Ceil(max(left, 0).Seconds())), PeerReachable: f.peerOK}}})
}

func (f *follower) quitting() bool {
	f.n.mu.Lock()
	defer f.n.mu.Unlock()
	return f.o.quit
}

func (f *follower) setGranted(on bool) {
	f.granted = on
	f.n.mu.Lock()
	f.o.granted = on
	f.n.mu.Unlock()
	f.n.sessionsChanged()
}

func (f *follower) send(u *ipcpb.ConnectUpdate) error {
	u.RequestId = f.rid
	f.n.mu.Lock()
	switch v := u.Update.(type) {
	case *ipcpb.ConnectUpdate_Grant:
		f.o.grant = v.Grant
	case *ipcpb.ConnectUpdate_Displays:
		// 之后再点连接、接进这次会话的主界面（rejoin）要拿到最新的显示器。换一份新的，不改原来那份：它可能正在另一条流上发送
		g := proto.Clone(f.o.grant).(*ipcpb.Grant)
		g.Displays = v.Displays.Displays
		f.o.grant = g
	case *ipcpb.ConnectUpdate_Ended:
		f.o.end = v.Ended
	}
	f.n.mu.Unlock()
	return f.stream.Send(u)
}
