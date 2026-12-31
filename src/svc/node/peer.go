// 设备间协议的服务端和客户端（peer.proto，单向门 U-1）：握手、状态订阅、请求控制，以及发现其他电脑、拼设备列表（R-004、R-005）。
package node

import (
	"context"
	"sort"
	"sync"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	grpcpeer "google.golang.org/grpc/peer"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/admission"
	onet "meridiandesk/svc/net"
	"meridiandesk/svc/peercache"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

// peerServer 是设备间协议的服务端（peer.proto）。身份一律按 TCP 对端地址 WhoIs，消息里不带身份。
type peerServer struct {
	peerpb.UnimplementedPeerServer
	n      *Node
	direct bool // 公网直连入口上的（R-036）：按 TLS 客户端证书认人，不 WhoIs
}

// caller 返回调用方的组网地址和 WhoIs 结果。
func (s *peerServer) caller(ctx context.Context) (string, onet.Who, error) {
	if s.direct {
		return directCaller(ctx)
	}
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

// Hello 回本机的版本和安装编号。发起方的大版本比本机旧时，查本机的表告诉它要升级到哪个版本（D-14，较旧的一方不查表）。
func (s *peerServer) Hello(ctx context.Context, req *peerpb.HelloRequest) (*peerpb.HelloReply, error) {
	addr, _, err := s.caller(ctx)
	if err != nil {
		return nil, err
	}
	s.n.noteCaller(addr, req.InstallId)
	o := s.n.o
	r := &peerpb.HelloReply{ProtocolVersion: &peerpb.ProtocolVersion{Major: o.Protocol.Major, Minor: o.Protocol.Minor},
		AppVersion: o.AppVersion, InstallId: o.InstallID, Os: o.OS, OsDisplay: o.OSDisplay, FormFactor: o.FormFactor}
	if req.GetProtocolVersion().GetMajor() < o.Protocol.Major {
		r.MinAppVersion = o.VersionTable[o.Protocol.Major]
	}
	return r, nil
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
	if req.Resume {
		return n.resumeControl(id, addr, stream)
	}
	ch := make(chan *peerpb.ControlUpdate, 16)
	n.mu.Lock()
	if _, dup := n.controls[id]; dup {
		n.mu.Unlock()
		return status.Error(codes.AlreadyExists, "同一请求编号的流已经开着") // 重复送达只处理一次
	}
	if n.controllingLocked(addr) { // 本机正控制着它：不能反过来（node/mutual.go）
		n.mu.Unlock()
		n.o.Log.Info("拒绝控制请求：本机正在控制这台电脑", "request", req.RequestId)
		return stream.Send(&peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Refused{Refused: &peerpb.Refused{Code: "MUTUAL_CONTROL"}}})
	}
	if code := n.notReadyLocked(); code != "" {
		n.mu.Unlock()
		return stream.Send(&peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Refused{Refused: &peerpb.Refused{Code: code}}})
	}
	self := n.o.Net.State().Self
	from := admission.Requester{Person: admission.PersonID(who.UserID), Name: who.UserName, Login: who.UserLogin, Device: who.NodeName,
		Owner: who.UserID == self.UserID}
	if s.direct {
		n.mu.Unlock()
		var code string
		if from, code = n.admitDirect(req, who); code != "" {
			return stream.Send(&peerpb.ControlUpdate{Update: &peerpb.ControlUpdate_Refused{Refused: &peerpb.Refused{Code: code}}})
		}
		n.mu.Lock()
		if _, dup := n.controls[id]; dup {
			n.mu.Unlock()
			return status.Error(codes.AlreadyExists, "同一请求编号的流已经开着")
		}
	}
	n.controls[id] = &control{ch: ch, addr: addr, direct: s.direct}
	n.mu.Unlock()
	n.handle(admission.Requested{Now: n.o.Clock.Now(), Request: admission.Request{
		ID: id, FP: admission.CertFP(req.StreamClientCertSha256), Addr: admission.Addr(addr), Display: req.DisplayIndex, From: from}})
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
	// 两边设备间协议大版本不同时（R-017、D-14）：minApp 是“需升级到 ≥ x.y”的 x.y，upgradeSelf 为真表示要升级的是本机。
	// 不兼容时不订阅对方状态（状态消息的含义可能变了），列表只显示版本过旧。
	minApp      string
	upgradeSelf bool
}

// pingResult 是一次“重新检测”的结果（R-008）。
type pingResult struct {
	onet.PingResult
	at time.Time
}

// pingFresh 是“重新检测”结果盖过组网状态的时长：tailscaled 的直连路径要过一阵才因为不通而作废，
// 刚测过的结果比它准；过了这段时间以组网状态为准。
const pingFresh = 2 * time.Minute

// peerRetry：有认识的电脑在线却没回应时，隔这么久再握一次手。只靠组网状态变化来触发的话，
// 对方刚开机、刚睡醒那一下没赶上，就会一直显示连不上，要重启软件才好（bugfix.md 2026-12-31）。
const peerRetry = 30 * time.Second

// watchRetry 是状态订阅断了以后隔多久重订；peerLostAfter 是一直订不上多久后不再当它在线（测试里调小）。
var watchRetry, peerLostAfter = 5 * time.Second, 20 * time.Second

// discover 每当组网状态变化，对新出现的在线节点握手（3 秒超时），成功后订阅它的状态（design.md「发现与设备列表」）。
// 没回应的（iPhone、没装本软件的设备、同一台电脑上官方客户端的节点）不进列表。
func (n *Node) discover(ctx context.Context) {
	retry := time.NewTicker(peerRetry)
	defer retry.Stop()
	for {
		ch := n.o.Net.Changed()
		n.Discover(ctx)
		n.applyFirewall()
		for again := false; !again; {
			select {
			case <-ctx.Done():
				n.forgetAll()
				return
			case <-ch:
				again = true
			case <-retry.C:
				again = n.anySilent()
			}
		}
	}
}

// Discover 按此刻的组网状态发现一遍：去掉离线的，和新上线的握手、拿到第一条状态（都并行，各 3 秒超时），
// 全部结束后推设备列表。一次只跑一遍（discMu），后来的等前一遍完再按最新状态跑。
// 组网状态变化时 discover 自动调；验收测试构建在应用完假组网下发的状态后也同步调一次再回报，
// 驱动读列表时握手已经结束，不靠“列表安静一会儿”去猜（fakenet）。ctx 要活到服务结束：订阅对方状态的流挂在它上面。
func (n *Node) Discover(ctx context.Context) {
	n.discMu.Lock()
	defer n.discMu.Unlock()
	st := n.o.Net.State()
	now := n.o.Clock.Now()
	n.mu.Lock()
	for id := range n.silent {
		if !online(st, id) {
			n.silentLocked(id, false)
		}
	}
	for id, p := range n.peers {
		if !online(st, id) {
			p.cancel()
			delete(n.peers, id)
			n.cacheErr(n.o.Peers.Seen(id, now)) // 离线那一刻就是“上次在线”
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
	var wg sync.WaitGroup
	for _, p := range todo {
		wg.Add(1)
		go func() {
			defer wg.Done()
			n.hello(ctx, p)
		}()
	}
	wg.Wait()
	// 提醒在推列表之前、用这一遍的状态判：握手完了新电脑才在对端缓存里（才算“我的电脑”）；用这一遍的 st 而不是重读，
	// 不然开机后刚握手就断网的电脑，判的时候读到的已经是离线，从没“见过它在线”，就漏了提醒（K-10 实测时的偶发失败）
	n.checkAlerts(st)
	n.checkShares(st)
	n.pushDevices()
	n.pushAccount()
}

// forgetAll 在组网服务退出时把还在线的电脑的上次在线时间记成现在：下次启动它们要是离线了，“N 天前在线”才对。
func (n *Node) forgetAll() {
	now := n.o.Clock.Now()
	n.mu.Lock()
	defer n.mu.Unlock()
	for id := range n.peers {
		n.cacheErr(n.o.Peers.Seen(id, now))
	}
}

func (n *Node) cacheErr(err error) {
	if err != nil {
		n.o.Log.Warn("写对端缓存出错，离线的电脑重启后可能不显示", "err", err)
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
	mine := n.o.Protocol
	req := &peerpb.HelloRequest{ProtocolVersion: &peerpb.ProtocolVersion{Major: mine.Major, Minor: mine.Minor},
		AppVersion: n.o.AppVersion, InstallId: n.o.InstallID}
	h, err := c.Hello(hctx, req)
	// 回了“不认识”说明那边装着本软件，只是它的组网状态比我们晚一步（刚登录、刚分享）：3 秒内接着问。
	// 只问一次的话要等组网状态下次变化，那台电脑可能一直不出现在列表里（bugfix.md 2026-12-31）
	for status.Code(err) == codes.PermissionDenied && hctx.Err() == nil {
		select {
		case <-hctx.Done():
		case <-time.After(200 * time.Millisecond):
			h, err = c.Hello(hctx, req)
		}
	}
	if err != nil {
		conn.Close()
		n.mu.Lock()
		if ctx.Err() == nil {
			n.silentLocked(p.ID, true)
		}
		n.mu.Unlock()
		return // 没装本软件，或者暂时连不上：组网状态变化时、过 peerRetry 再试
	}
	info := &peerInfo{node: p, hello: h}
	// 版本兼容（D-14）：较新的一方查表。对方较新时表在对方，它放在 min_app_version 里；本机较新时查自己的表
	switch their := h.GetProtocolVersion().GetMajor(); {
	case their > mine.Major:
		info.minApp, info.upgradeSelf = h.MinAppVersion, true
	case their < mine.Major:
		info.minApp = n.o.VersionTable[mine.Major]
	}
	wctx, wcancel := context.WithCancel(ctx)
	info.cancel = wcancel
	n.mu.Lock()
	if _, dup := n.peers[p.ID]; dup {
		n.mu.Unlock()
		wcancel()
		conn.Close()
		return
	}
	n.peers[p.ID] = info
	n.silentLocked(p.ID, false)
	old, _ := n.o.Peers.Get(p.ID)
	n.cacheErr(n.o.Peers.Put(peercache.Entry{NodeID: p.ID, InstallID: h.InstallId, Name: p.Name, OS: h.Os, OSDisplay: h.OsDisplay, FormFactor: h.FormFactor,
		AppVersion: h.AppVersion, FileVault: old.FileVault, LastSeen: n.o.Clock.Now()}))
	n.mu.Unlock()
	if info.minApp != "" || info.upgradeSelf {
		conn.Close()
	} else {
		first := make(chan struct{})
		go func() {
			defer conn.Close()
			n.watchStatus(wctx, info, c, first)
		}()
		select { // 等第一条状态（订阅时对方先推一条）：列表第一次出现这台电脑时开放与否、占用与否就是对的
		case <-first:
		case <-time.After(3 * time.Second):
		case <-ctx.Done():
		}
	}
	n.pushDevices()
}

// watchStatus 订阅对方状态直到 ctx 结束；流断了 5 秒后重订（peer.proto WatchStatus）。收到第一条状态时关闭 first。
// 一直订不上满 peerLostAfter 就从在线的里去掉、结束，由 discover 重新握手：组网说它在线不等于它的软件还连得上，
// 不去掉的话列表一直是断开前的样子，看着能连、点了连不上（bugfix.md 2026-12-31）。
func (n *Node) watchStatus(ctx context.Context, info *peerInfo, c peerpb.PeerClient, first chan struct{}) {
	var once sync.Once
	id, heard := info.node.ID, time.Now()
	for ctx.Err() == nil {
		stream, err := c.WatchStatus(ctx, &peerpb.GetStatusRequest{})
		for err == nil {
			var s *peerpb.Status
			if s, err = stream.Recv(); err == nil {
				heard = time.Time{}
				n.mu.Lock()
				if p, ok := n.peers[id]; ok {
					p.status = s
					// 记下 FileVault：那台 Mac 重启后停在 FileVault 解锁界面时已经离线，只能靠上次知道的（R-011）
					if e, ok := n.o.Peers.Get(id); ok && e.FileVault != s.Filevault {
						e.FileVault = s.Filevault
						n.cacheErr(n.o.Peers.Put(e))
					}
				}
				n.mu.Unlock()
				n.pushDevices()
				once.Do(func() { close(first) })
			}
		}
		if heard.IsZero() {
			heard = time.Now() // 流刚断：从现在起算
		}
		if ctx.Err() == nil && time.Since(heard) >= peerLostAfter {
			n.dropPeer(info)
			return
		}
		select {
		case <-ctx.Done():
		case <-time.After(watchRetry):
		}
	}
}

// dropPeer 把在线却一直没回应的电脑从握手过的里去掉，列表改写“连不上”。
func (n *Node) dropPeer(info *peerInfo) {
	id := info.node.ID
	n.mu.Lock()
	if n.peers[id] != info {
		n.mu.Unlock()
		return
	}
	info.cancel()
	delete(n.peers, id)
	n.silentLocked(id, true)
	n.cacheErr(n.o.Peers.Seen(id, n.o.Clock.Now()))
	n.mu.Unlock()
	n.o.Log.Info("组网里在线，但它的 Meridian Desk 没回应，先当作连不上", "for", info.node.Name)
	n.pushDevices()
}

// deviceList 是此刻的设备列表（ipc.DeviceList），按分组、名字排序。
//
// 从组网状态里本机能看到的节点出发：握手过的按实时状态显示，没握手上的（离线、组网服务没在跑）按对端缓存显示“离线”，
// 都没有的不显示（iPhone、没装本软件的设备）。同一个安装编号的几个节点合成一行，在线的优先（R-004）；
// 本机自己别的节点（重新登录后留下的旧节点）并进本机那一行。缓存只补充组网状态里还在的节点。
func (n *Node) deviceList() *ipcpb.DeviceList {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.deviceListLocked()
}

// deviceListLocked 同 deviceList，调用方持有 mu。
func (n *Node) deviceListLocked() *ipcpb.DeviceList {
	st := n.o.Net.State()
	now := n.o.Clock.Now()
	l := &ipcpb.DeviceList{}
	if !st.LoggedIn {
		return l
	}
	l.Devices = append(l.Devices, &ipcpb.Device{Id: n.o.InstallID, Name: st.Self.Name, Group: "mine", IsSelf: true,
		Os: n.o.OS, OsDisplay: n.o.OSDisplay, FormFactor: n.o.FormFactor, AppVersion: n.o.AppVersion, Online: true, OpenForControl: n.settings.AllowControl,
		Label: selfLabel(n.statusLocked()), ControlledBy: n.selfControlledByLocked()})
	if n.hijackedLocked() {
		return l // 正被非本人控制：只给本机一行，别让控制者看到、点到主人的其他电脑（单向门 U-10）
	}
	rows := map[string]*ipcpb.Device{}
	var order []string
	for _, nd := range st.Peers {
		group := "mine"
		switch {
		case nd.UserID == st.Self.UserID:
		case nd.Shared:
			group = "shared"
		default:
			continue // 我分享出去后对方能被我看到的节点，不显示（design.md「发现与设备列表」）
		}
		var d *ipcpb.Device
		if p, ok := n.peers[nd.ID]; ok {
			d = n.liveRow(p, nd, now)
		} else {
			n.links.forget(nd.ID)
			e, ok := n.o.Peers.Get(nd.ID)
			if !ok {
				continue
			}
			d = offlineRow(e)
			d.Label = n.silentRowLabelLocked(nd)
		}
		if d.Id == n.o.InstallID {
			continue
		}
		d.Group = group
		if group == "shared" {
			d.OwnerName = nd.UserName
		}
		if old, ok := rows[d.Id]; ok {
			if !better(d, old) {
				continue
			}
		} else {
			order = append(order, d.Id)
		}
		rows[d.Id] = d
	}
	for _, id := range order {
		l.Devices = append(l.Devices, rows[id])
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

// better：同一台电脑的两个节点留哪个。在线的优先；都离线时留上次在线晚的。
func better(d, old *ipcpb.Device) bool {
	if d.Online != old.Online {
		return d.Online
	}
	return !d.Online && d.LastSeen > old.LastSeen // RFC 3339 同一时区，字符串比较即时间先后
}

// liveRow 是握手过、此刻在线的一台电脑。
func (n *Node) liveRow(p *peerInfo, nd onet.Node, now time.Time) *ipcpb.Device {
	d := &ipcpb.Device{Id: p.hello.InstallId, Name: nd.Name, Os: p.hello.Os, OsDisplay: p.hello.OsDisplay, FormFactor: p.hello.FormFactor,
		AppVersion: p.hello.AppVersion, Online: true, Link: n.linkLocked(nd, now)}
	if p.minApp != "" || p.upgradeSelf {
		d.Label, d.MinAppVersion, d.UpgradeSelf = "version_too_old", p.minApp, p.upgradeSelf
		return d
	}
	if s := p.status; s != nil {
		d.OpenForControl = s.AllowControl
		d.ControlledBy = s.ControlledBy
		d.DisplayCount = uint32(len(s.Displays))
		d.Displays = uiDisplays(s.Displays)
		d.Filevault = s.Filevault
		d.Label = peerLabel(s)
	}
	if d.Label == "" && n.controlledFromLocked(nd.Addr) {
		d.Label = "controlling_me" // 它正在控制本机，不能反过来控制它（node/mutual.go）
	}
	d.CanConnect = d.Label == ""
	return d
}

// offlineRow 是按对端缓存显示的离线电脑（R-004；FileVault 的 Mac 检查器另有说明，R-011）。
func offlineRow(e peercache.Entry) *ipcpb.Device {
	return &ipcpb.Device{Id: e.InstallID, Name: e.Name, Os: e.OS, OsDisplay: e.OSDisplay, FormFactor: e.FormFactor, AppVersion: e.AppVersion,
		LastSeen: e.LastSeen.UTC().Format(time.RFC3339), Filevault: e.FileVault, Label: "offline", Link: &ipcpb.Link{Kind: "none"}}
}

// linkLocked 是到那台电脑的连接方式（R-008）：刚“重新检测”过用检测结果，否则用组网状态。
func (n *Node) linkLocked(nd onet.Node, now time.Time) *ipcpb.Link {
	direct, relay := nd.Direct, nd.Relay
	var latency time.Duration
	if r, ok := n.pings[nd.ID]; ok {
		latency = r.Latency
		if now.Sub(r.at) < pingFresh {
			direct, relay = r.Direct, r.Relay
		}
	}
	l := &ipcpb.Link{Kind: "relay", RelayName: relay, LatencyMs: uint32(latency / time.Millisecond),
		LatencySamples: append([]uint32(nil), n.samples[nd.ID]...)}
	l.Settling = n.links.note(n.o.Log, nd, direct, relay, now)
	if direct {
		l.Kind, l.RelayName = "direct", ""
	}
	return l
}

// recheck 对设备的每个在线节点做一次组网 ping（10 秒超时，R-008），记下结果后推新的设备列表。
func (n *Node) recheck(ctx context.Context, deviceID string) string {
	n.mu.Lock()
	var nodes []onet.Node
	for _, p := range n.peers {
		if p.hello.InstallId == deviceID {
			nodes = append(nodes, p.node)
		}
	}
	n.mu.Unlock()
	if len(nodes) == 0 {
		return "UNAVAILABLE"
	}
	ctx, cancel := context.WithTimeout(ctx, 10*time.Second)
	defer cancel()
	code := "UNAVAILABLE"
	for _, nd := range nodes {
		r, err := n.o.Net.Ping(ctx, nd.Addr)
		if err != nil {
			n.o.Log.Info("重新检测没 ping 通", "node", nd.ID, "err", err)
			continue
		}
		n.mu.Lock()
		n.pings[nd.ID] = pingResult{PingResult: r, at: n.o.Clock.Now()}
		n.mu.Unlock()
		code = ""
	}
	n.pushDevices()
	return code
}

// peerLabel 是别的电脑那一行的状态标签（src/protocol/errors.md「状态标签」）。一台电脑同时有几种情况时，
// 先说“要那台电脑前的人做什么”（登录），再说开关和权限，最后才是被占用：前面的不解决，后面的说了也连不上。
func peerLabel(s *peerpb.Status) string {
	switch {
	case s.HostState == peerpb.HostState_HOST_STATE_WAITING_LOGIN:
		return "waiting_login"
	case s.HostState == peerpb.HostState_HOST_STATE_ABNORMAL:
		return "host_abnormal" // 在开关之前：要本机主人远程重启，关着允许被控时也该知道推流坏了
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
	case s.ControlledBy != "":
		return "busy"
	}
	return ""
}

// selfControlledByLocked 是本机那行写的控制者，没人控制时为空。和提示条一样带控制端电脑名（术语表「控制者显示名」）：
// 控制自己电脑的多半是本人，只写人名看不出是从哪台来的。只进本机的列表，不发给别的电脑。调用方持有 mu。
func (n *Node) selfControlledByLocked() string {
	who, _, ok := n.adm.Controller()
	if !ok {
		return ""
	}
	if who.Device == "" {
		return who.Name
	}
	return who.Name + "（" + who.Device + "）"
}

// pushDevices 算好就发，都在 mu 里：几处同时推时，后算的不会先发。
func (n *Node) pushDevices() {
	n.mu.Lock()
	defer n.mu.Unlock()
	n.devSubs.send(n.deviceListLocked())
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

// RemoteRestart 重启本机的推流进程（R-009）：只接受和本机同一用户编号的电脑，别人（被分享人）回 PERMISSION_DENIED
// （design.md「远程重启和兜底」、威胁表“越权”一行）；同一请求编号重复送达只重启一次。
// 本机没守护推流进程（开发机没装推流程序）时回 UNAVAILABLE。
func (s *peerServer) RemoteRestart(ctx context.Context, req *peerpb.RemoteRestartRequest) (*peerpb.Ack, error) {
	_, who, err := s.caller(ctx)
	if err != nil {
		return nil, err
	}
	n := s.n
	if who.UserID == "" || who.UserID != n.o.Net.State().Self.UserID {
		n.o.Log.Warn("拒绝别人远程重启推流服务", "user", who.UserID)
		return &peerpb.Ack{Code: "PERMISSION_DENIED"}, nil
	}
	if n.host == nil {
		return &peerpb.Ack{Code: "UNAVAILABLE"}, nil
	}
	n.mu.Lock()
	dup := n.restarts[req.RequestId]
	n.restarts[req.RequestId] = true // 只有本人能走到这里、每次点一下才一条，不用清
	n.mu.Unlock()
	if !dup {
		n.host.RemoteRestart()
		// 整个软件重启（2026-12-11 起）：推流进程照旧先重启（T-R009 验的那一段），回了成功再让组网服务退出、
		// 由系统拉起，新组网服务替换掉后台模式（Options.AgentRestart）。这个构建不能自己重启时只重启推流进程
		if req.Whole && n.o.Restart != nil {
			n.o.Log.Info("主人要求远程重启整个软件")
			time.AfterFunc(500*time.Millisecond, func() { n.o.Restart(false) })
		}
	}
	return &peerpb.Ack{}, nil
}
