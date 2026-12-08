// 设备间协议的服务端和客户端（peer.proto，单向门 U-1）：握手、状态订阅、请求控制，以及发现其他电脑、拼设备列表（R-004、R-005）。
package node

import (
	"context"
	"sort"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	grpcpeer "google.golang.org/grpc/peer"
	"google.golang.org/grpc/status"

	"onedesk/svc/admission"
	onet "onedesk/svc/net"
	"onedesk/svc/protocol/ipcpb"
	"onedesk/svc/protocol/peerpb"
)

// peerServer 是设备间协议的服务端（peer.proto）。身份一律按 TCP 对端地址 WhoIs，消息里不带身份。
type peerServer struct {
	peerpb.UnimplementedPeerServer
	n *Node
}

// caller 返回调用方的组网地址和 WhoIs 结果。
func (s *peerServer) caller(ctx context.Context) (string, onet.Who, error) {
	p, ok := grpcpeer.FromContext(ctx)
	if !ok {
		return "", onet.Who{}, status.Error(codes.Unauthenticated, "没有对端地址")
	}
	addr := addrOnly(p.Addr.String())
	who, err := s.n.o.Net.WhoIs(addr)
	if err != nil {
		return "", onet.Who{}, status.Error(codes.PermissionDenied, "WhoIs 不认识对端")
	}
	return addr, who, nil
}

func (s *peerServer) Hello(ctx context.Context, _ *peerpb.HelloRequest) (*peerpb.HelloReply, error) {
	if _, _, err := s.caller(ctx); err != nil {
		return nil, err
	}
	o := s.n.o
	return &peerpb.HelloReply{ProtocolVersion: &peerpb.ProtocolVersion{Major: ProtocolMajor, Minor: ProtocolMinor},
		AppVersion: o.AppVersion, InstallId: o.InstallID, Os: o.OS, OsDisplay: o.OSDisplay}, nil
}

func (s *peerServer) GetStatus(ctx context.Context, _ *peerpb.GetStatusRequest) (*peerpb.Status, error) {
	if _, _, err := s.caller(ctx); err != nil {
		return nil, err
	}
	s.n.mu.Lock()
	defer s.n.mu.Unlock()
	return s.n.statusLocked(), nil
}

// WatchStatus 订阅时先推一条当前状态，之后一变就推（一致性检查 Q1）。
func (s *peerServer) WatchStatus(_ *peerpb.GetStatusRequest, stream grpc.ServerStreamingServer[peerpb.Status]) error {
	if _, _, err := s.caller(stream.Context()); err != nil {
		return err
	}
	n := s.n
	n.mu.Lock()
	id, ch := n.statSubs.add()
	ch <- n.statusLocked()
	n.mu.Unlock()
	defer func() { n.mu.Lock(); n.statSubs.remove(id); n.mu.Unlock() }()
	return pump(stream.Context(), ch, stream.Send)
}

// RequestControl 把请求交给准入状态机，再把它给这个请求的动作原样转成流里的消息（design.md「请求控制和放行」）。
func (s *peerServer) RequestControl(req *peerpb.ControlRequest, stream grpc.ServerStreamingServer[peerpb.ControlUpdate]) error {
	addr, who, err := s.caller(stream.Context())
	if err != nil {
		return err
	}
	n := s.n
	id := admission.RequestID(req.RequestId)
	ch := make(chan *peerpb.ControlUpdate, 16)
	n.mu.Lock()
	if _, dup := n.controls[id]; dup {
		n.mu.Unlock()
		return status.Error(codes.AlreadyExists, "同一请求编号的流已经开着") // 重复送达只处理一次
	}
	if code := n.notReadyLocked(); code != "" {
		n.mu.Unlock()
		return stream.Send(&peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Refused{Refused: &peerpb.Refused{Code: code}}})
	}
	n.controls[id] = &control{ch: ch, addr: addr}
	self := n.o.Net.State().Self
	n.mu.Unlock()
	n.handle(admission.Requested{Now: n.o.Clock.Now(), Request: admission.Request{
		ID: id, FP: admission.CertFP(req.StreamClientCertSha256), Addr: admission.Addr(addr), Display: req.DisplayIndex,
		From: admission.Requester{Person: admission.PersonID(who.UserID), Name: who.UserName, Device: who.NodeName,
			Owner: who.UserID == self.UserID}}})
	// 流断了不结束会话、也不撤销请求：控制端会重连推流或调 CancelRequest（design.md 第 3 条）
	defer func() {
		n.mu.Lock()
		if c, ok := n.controls[id]; ok && c.ch == ch {
			delete(n.controls, id)
		}
		n.mu.Unlock()
	}()
	return pump(stream.Context(), ch, stream.Send)
}

func (s *peerServer) CancelRequest(ctx context.Context, req *peerpb.CancelRequestMessage) (*peerpb.Ack, error) {
	if !s.sameCaller(ctx, req.RequestId) {
		return &peerpb.Ack{Code: "PERMISSION_DENIED"}, nil
	}
	s.n.handle(admission.Canceled{ID: admission.RequestID(req.RequestId), Now: s.n.o.Clock.Now()})
	return &peerpb.Ack{}, nil
}

func (s *peerServer) EndSession(ctx context.Context, req *peerpb.EndSessionRequest) (*peerpb.Ack, error) {
	if !s.sameCaller(ctx, req.RequestId) {
		return &peerpb.Ack{Code: "PERMISSION_DENIED"}, nil
	}
	s.n.handle(admission.ControllerEnded{ID: admission.RequestID(req.RequestId), Now: s.n.o.Clock.Now()})
	return &peerpb.Ack{}, nil
}

// sameCaller：只有发起这次请求的那台控制端能取消、结束它。流已经断了（找不到记录）时按 WhoIs 认不出来，拒绝。
func (s *peerServer) sameCaller(ctx context.Context, requestID string) bool {
	addr, _, err := s.caller(ctx)
	if err != nil {
		return false
	}
	s.n.mu.Lock()
	defer s.n.mu.Unlock()
	c, ok := s.n.controls[admission.RequestID(requestID)]
	return ok && c.addr == addr
}

// pump 把通道里的消息一条条发出去，通道关了（最后一条已发）或流断了就结束。
func pump[T any](ctx context.Context, ch <-chan *T, send func(*T) error) error {
	for {
		select {
		case <-ctx.Done():
			return nil
		case m, ok := <-ch:
			if !ok {
				return nil
			}
			if err := send(m); err != nil {
				return err
			}
		}
	}
}

// ---- 发现其他电脑（控制端这一侧） ----

// peerInfo 是握手过的一台电脑。
type peerInfo struct {
	node   onet.Node
	hello  *peerpb.HelloReply
	status *peerpb.Status
	cancel context.CancelFunc // 停掉它的 WatchStatus
}

// discover 每当组网状态变化，对新出现的在线节点握手（3 秒超时），成功后订阅它的状态（design.md「发现与设备列表」）。
// 没回应的（iPhone、没装本软件的设备）不进列表。
func (n *Node) discover(ctx context.Context) {
	for {
		ch := n.o.Net.Changed()
		st := n.o.Net.State()
		n.mu.Lock()
		for id, p := range n.peers {
			if !online(st, id) {
				p.cancel()
				delete(n.peers, id)
			}
		}
		var todo []onet.Node
		if st.LoggedIn {
			for _, p := range st.Peers {
				if _, ok := n.peers[p.ID]; !ok && p.Online {
					todo = append(todo, p)
				}
			}
		}
		n.mu.Unlock()
		for _, p := range todo {
			go n.hello(ctx, p)
		}
		n.pushDevices()
		n.pushAccount()
		select {
		case <-ctx.Done():
			return
		case <-ch:
		}
	}
}

func online(st onet.State, id string) bool {
	for _, p := range st.Peers {
		if p.ID == id {
			return p.Online
		}
	}
	return false
}

func (n *Node) hello(ctx context.Context, p onet.Node) {
	conn, err := n.dialPeer(p.Addr)
	if err != nil {
		return
	}
	c := peerpb.NewPeerClient(conn)
	hctx, cancel := context.WithTimeout(ctx, 3*time.Second)
	defer cancel()
	h, err := c.Hello(hctx, &peerpb.HelloRequest{ProtocolVersion: &peerpb.ProtocolVersion{Major: ProtocolMajor, Minor: ProtocolMinor},
		AppVersion: n.o.AppVersion, InstallId: n.o.InstallID})
	if err != nil {
		conn.Close()
		return // 没装本软件，或者暂时连不上：下次组网状态变化再试
	}
	wctx, wcancel := context.WithCancel(ctx)
	n.mu.Lock()
	if _, dup := n.peers[p.ID]; dup {
		n.mu.Unlock()
		wcancel()
		conn.Close()
		return
	}
	n.peers[p.ID] = &peerInfo{node: p, hello: h, cancel: wcancel}
	n.mu.Unlock()
	go func() {
		defer conn.Close()
		n.watchStatus(wctx, p.ID, c)
	}()
	n.pushDevices()
}

// watchStatus 订阅对方状态直到 ctx 结束；流断了 5 秒后重订（peer.proto WatchStatus）。
func (n *Node) watchStatus(ctx context.Context, id string, c peerpb.PeerClient) {
	for ctx.Err() == nil {
		stream, err := c.WatchStatus(ctx, &peerpb.GetStatusRequest{})
		for err == nil {
			var s *peerpb.Status
			if s, err = stream.Recv(); err == nil {
				n.mu.Lock()
				if p, ok := n.peers[id]; ok {
					p.status = s
				}
				n.mu.Unlock()
				n.pushDevices()
			}
		}
		select {
		case <-ctx.Done():
		case <-time.After(5 * time.Second):
		}
	}
}

// deviceList 是此刻的设备列表（ipc.DeviceList），按分组、名字排序。
func (n *Node) deviceList() *ipcpb.DeviceList {
	st := n.o.Net.State()
	n.mu.Lock()
	defer n.mu.Unlock()
	l := &ipcpb.DeviceList{}
	if !st.LoggedIn {
		return l
	}
	l.Devices = append(l.Devices, &ipcpb.Device{Id: n.o.InstallID, Name: st.Self.Name, Group: "mine", IsSelf: true,
		Os: n.o.OS, OsDisplay: n.o.OSDisplay, AppVersion: n.o.AppVersion, Online: true, OpenForControl: n.settings.AllowControl,
		Label: selfLabel(n.statusLocked())})
	for _, p := range n.peers {
		group := "mine"
		switch {
		case p.node.UserID == st.Self.UserID:
		case p.node.Shared:
			group = "shared"
		default:
			continue // 我分享出去后对方能被我看到的节点，不显示（design.md「发现与设备列表」）
		}
		d := &ipcpb.Device{Id: p.hello.InstallId, Name: p.node.Name, Group: group, Os: p.hello.Os, OsDisplay: p.hello.OsDisplay,
			AppVersion: p.hello.AppVersion, Online: true, CanConnect: true, Link: &ipcpb.Link{Kind: "direct"}}
		if group == "shared" {
			d.OwnerName = p.node.UserName
		}
		if s := p.status; s != nil {
			d.OpenForControl = s.AllowControl
			d.ControlledBy = s.ControlledBy
			d.DisplayCount = uint32(len(s.Displays))
			for _, x := range s.Displays {
				d.Displays = append(d.Displays, &ipcpb.Display{Index: x.Index, Primary: x.Primary, Name: x.Name, Width: x.Width, Height: x.Height})
			}
			d.Filevault = s.Filevault
			d.Label = peerLabel(s)
		}
		d.CanConnect = d.Label == ""
		l.Devices = append(l.Devices, d)
	}
	sort.SliceStable(l.Devices[1:], func(i, j int) bool {
		a, b := l.Devices[1+i], l.Devices[1+j]
		if a.Group != b.Group {
			return a.Group == "mine"
		}
		return a.Name < b.Name
	})
	return l
}

// peerLabel 是别的电脑那一行的状态标签（src/protocol/errors.md「状态标签」）。一台电脑同时有几种情况时，
// 先说“要那台电脑前的人做什么”（登录），再说开关和权限，最后才是被占用：前面的不解决，后面的说了也连不上。
func peerLabel(s *peerpb.Status) string {
	switch {
	case s.HostState == peerpb.HostState_HOST_STATE_WAITING_LOGIN:
		return "waiting_login"
	case !s.AllowControl:
		return "not_open"
	case !s.PermissionsOk:
		return "missing_permission"
	case s.ControlledBy != "":
		return "busy"
	}
	return ""
}

// selfLabel 是本机那一行的状态：空表示“可被控”（errors.md「状态标签」本机行）。
func selfLabel(s *peerpb.Status) string {
	switch {
	case !s.AllowControl:
		return "not_open"
	case !s.PermissionsOk:
		return "missing_permission"
	}
	return ""
}

func (n *Node) pushDevices() {
	l := n.deviceList()
	n.mu.Lock()
	n.devSubs.send(l)
	n.mu.Unlock()
}

// peerByDevice 找设备编号对应的在线节点。
func (n *Node) peerByDevice(id string) (*peerInfo, bool) {
	n.mu.Lock()
	defer n.mu.Unlock()
	for _, p := range n.peers {
		if p.hello.InstallId == id {
			return p, true
		}
	}
	return nil, false
}

func addrOnly(hostport string) string {
	for i := len(hostport) - 1; i >= 0; i-- {
		if hostport[i] == ':' {
			return hostport[:i]
		}
	}
	return hostport
}
