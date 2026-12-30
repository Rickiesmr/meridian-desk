// 公网 IPv6 直连（R-036，docs/adr/0002-公网直连.md；用户 2026-12-11：“不走 Tailscale，用公网直连，用公网 ipv6”）。
//
// 被控端：分享管理页打开「公网直连」后，在本机公网固定 IPv6 地址的 47911 端口上另开一个设备间协议入口，传输加 TLS。
// 这个入口只放请求控制和会话里用到的几个方法（directMethods），按客户端证书指纹认人（direct.PersonID），
// 请求控制要带当前 PIN（总是允许过的人免 PIN、也不弹窗，同组网里总是允许的人）。地址、开关变了每 60 秒或一改设置就对一遍。
// 控制端：主界面用连接码连（ipc.Connect 带 direct_code），先做一次 TLS 握手核对对方证书指纹，再走和组网里一样的
// RequestControl 流程；dialPeer 遇到连接码里的地址就用 TLS 直接拨，不经组网。
//
// 这一版只做控制端到被控端的方向：被控端往控制端推（剪贴板、拖文件、从被控端拿文件）要被控端回拨控制端，
// 直连的控制端没有入口，回 DIRECT_ONE_WAY（spec.md 待复核 R-036）。
package node

import (
	"context"
	"crypto/tls"
	"encoding/pem"
	"errors"
	stdnet "net"
	"net/netip"
	"strings"
	"sync"
	"time"
	"unicode"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/credentials"
	"google.golang.org/grpc/keepalive"
	grpcpeer "google.golang.org/grpc/peer"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/direct"
	onet "meridiandesk/svc/net"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
	"meridiandesk/svc/timing"
)

// directRecheck 是重新找公网地址的间隔：运营商换了前缀（家用宽带重拨），一分钟内跟上，分享管理页上的连接码随之变。
const directRecheck = time.Minute

// directPreflight 是控制端连之前握手核对证书的时限：公网上连不进来（光猫挡了）多半是一直没回应，不能让人干等。
const directPreflight = 8 * time.Second

// directMethods 是公网入口放行的方法。状态订阅、远程重启、兜底、改名这些只给组网里的自己人，公网上不开。
var directMethods = map[string]bool{
	"/meridiandesk.peer.v1.Peer/Hello":           true,
	"/meridiandesk.peer.v1.Peer/RequestControl":  true,
	"/meridiandesk.peer.v1.Peer/CancelRequest":   true,
	"/meridiandesk.peer.v1.Peer/EndSession":      true,
	"/meridiandesk.peer.v1.Peer/SwitchDisplay":   true,
	"/meridiandesk.peer.v1.Peer/SetDisplayScale": true,
	"/meridiandesk.peer.v1.Peer/PushClipboard":   true,
	"/meridiandesk.peer.v1.Peer/PushFileChunk":   true,
	"/meridiandesk.peer.v1.Peer/OfferFiles":      true,
	"/meridiandesk.peer.v1.Peer/RequestFile":     true,
}

// directState 是被控端公网入口此刻的样子。除 mu 外由 Node.mu 保护。
type directState struct {
	mu      sync.Mutex    // 一次只对一遍（定时和改设置可能同时来）；拿着它可以再拿 Node.mu，反过来不行
	guard   *direct.Guard // 开着时的 PIN；关了扔掉，再开换新的
	addr    netip.Addr    // 入口所在的公网地址；没开起来是零值
	port    uint16
	srv     *grpc.Server
	problem string // NO_IPV6、DIRECT_LISTEN_FAILED；正常为空
	poke    chan struct{}
}

// runDirect 按设置开关公网入口，直到 ctx 结束。
func (n *Node) runDirect(ctx context.Context) {
	for {
		n.reconcileDirect()
		select {
		case <-ctx.Done():
			n.closeDirect("")
			return
		case <-n.dir.poke:
		case <-time.After(directRecheck):
		}
	}
}

// reconcileDirect 让入口和设置、本机公网地址对上：开着就在当前公网地址上听，地址变了换，关了停。
func (n *Node) reconcileDirect() {
	d := &n.dir
	d.mu.Lock()
	defer d.mu.Unlock()
	n.mu.Lock()
	on := n.settings.DirectOn
	if on && d.guard == nil {
		d.guard = direct.NewGuard() // 服务重启后开关还开着：PIN 只在内存，换一个新的
	}
	if !on {
		d.guard = nil
	}
	n.mu.Unlock()
	if !on {
		n.closeDirect("")
		return
	}
	var addr netip.Addr
	ok := false
	if n.o.PublicIPv6 != nil {
		addr, ok = n.o.PublicIPv6()
	}
	if !ok {
		n.closeDirect("NO_IPV6")
		return
	}
	n.mu.Lock()
	same := d.srv != nil && d.addr == addr
	n.mu.Unlock()
	if same {
		return
	}
	n.closeDirect("")
	cfg, err := direct.ServerConfig(n.o.Identity.CertPEM, n.o.Identity.KeyPEM)
	if err != nil {
		n.o.Log.Error("公网直连的证书用不了", "err", err)
		n.closeDirect("DIRECT_LISTEN_FAILED")
		return
	}
	ln, err := stdnet.Listen("tcp", netip.AddrPortFrom(addr, uint16(n.o.DirectPort)).String())
	if err != nil {
		n.o.Log.Warn("公网直连的入口开不了", "err", err)
		n.closeDirect("DIRECT_LISTEN_FAILED")
		return
	}
	srv := grpc.NewServer(grpc.Creds(credentials.NewTLS(cfg)),
		grpc.KeepaliveEnforcementPolicy(keepalive.EnforcementPolicy{MinTime: timing.PeerKeepalive / 2}),
		grpc.ChainUnaryInterceptor(func(ctx context.Context, req any, info *grpc.UnaryServerInfo, h grpc.UnaryHandler) (any, error) {
			if !directMethods[peerMethod(info.FullMethod)] {
				return nil, status.Error(codes.PermissionDenied, "公网直连不开放这个方法")
			}
			return h(ctx, req)
		}),
		grpc.ChainStreamInterceptor(func(srv any, ss grpc.ServerStream, info *grpc.StreamServerInfo, h grpc.StreamHandler) error {
			if !directMethods[peerMethod(info.FullMethod)] {
				return status.Error(codes.PermissionDenied, "公网直连不开放这个方法")
			}
			return h(srv, ss)
		}))
	registerPeer(srv, &peerServer{n: n, direct: true})
	go func() { _ = srv.Serve(ln) }()
	port := uint16(ln.Addr().(*stdnet.TCPAddr).Port)
	n.mu.Lock()
	d.srv, d.addr, d.port, d.problem = srv, addr, port, ""
	n.mu.Unlock()
	n.o.Log.Info("公网直连入口已开", "port", port) // 地址不进日志：日志可能被发给别人看
	n.applyFirewall()
}

// closeDirect 停掉入口（有的话），记下为什么没开。调用方持有 dir.mu 或在 ctx 结束时。
func (n *Node) closeDirect(problem string) {
	n.mu.Lock()
	srv := n.dir.srv
	n.dir.srv, n.dir.addr, n.dir.port, n.dir.problem = nil, netip.Addr{}, 0, problem
	n.mu.Unlock()
	if srv != nil {
		srv.Stop()
		n.o.Log.Info("公网直连入口已关", "problem", problem)
	}
}

// directInfoLocked 是分享管理页“公网直连”一节。调用方持有 mu。
func (n *Node) directInfoLocked() *ipcpb.DirectInfo {
	d := &n.dir
	out := &ipcpb.DirectInfo{On: n.settings.DirectOn, Problem: d.problem}
	if !out.On {
		return out
	}
	if d.guard != nil {
		out.Pin = d.guard.PIN()
	}
	if d.srv != nil {
		if fp, ok := n.serverCodeFP(); ok {
			out.ConnectCode = direct.Code{Addr: d.addr, Port: d.port, FP: fp}.String()
			out.Address = d.addr.String()
		}
	}
	for _, p := range n.o.Always.List() {
		if direct.IsPerson(p.PersonID) {
			out.People = append(out.People, &ipcpb.Share{PersonId: p.PersonID, DisplayName: p.DisplayName, State: "direct", AlwaysAllow: true})
		}
	}
	return out
}

// serverCodeFP 是本机证书放进连接码的指纹。
func (n *Node) serverCodeFP() ([16]byte, bool) {
	b, _ := pem.Decode([]byte(n.o.Identity.CertPEM))
	if b == nil {
		return [16]byte{}, false
	}
	return direct.CodeFP(b.Bytes), true
}

// SetDirect 见 ipc.proto。
func (s *ipcServer) SetDirect(ctx context.Context, r *ipcpb.DirectSwitch) (*ipcpb.DirectInfo, error) {
	n := s.n
	info := func(code string) *ipcpb.DirectInfo {
		n.mu.Lock()
		defer n.mu.Unlock()
		out := n.directInfoLocked()
		if code != "" {
			out.Result = &ipcpb.Result{Code: code}
		}
		return out
	}
	if r.NewPin {
		n.dir.mu.Lock()
		if n.dir.guard != nil {
			n.dir.guard.Renew()
			n.o.Log.Info("公网直连换了 PIN")
		}
		n.dir.mu.Unlock()
		return info(""), nil
	}
	n.mu.Lock()
	opens := r.On && !n.settings.DirectOn
	n.mu.Unlock()
	if opens {
		if code := n.danger(ctx); code != "" { // 打开等于开一扇门：同允许被控（单向门 U-7）
			return info(code), nil
		}
	}
	n.mu.Lock()
	next := n.settings
	next.DirectOn = r.On
	if next != n.settings {
		if err := n.o.SaveSettings(next); err != nil {
			n.mu.Unlock()
			n.o.Log.Error("保存设置出错", "err", err)
			return info("INTERNAL"), nil
		}
		n.settings = next
	}
	n.mu.Unlock()
	n.o.Log.Info("公网直连开关", "on", r.On)
	n.reconcileDirect()
	n.applyFirewall()
	return info(""), nil
}

// directCaller 是公网入口上的调用方：地址（去掉方括号和 IPv4 映射，和推流授权钩子报的格式一样）和按证书认出的人。
func directCaller(ctx context.Context) (string, onet.Who, error) {
	p, ok := grpcpeer.FromContext(ctx)
	if !ok {
		return "", onet.Who{}, status.Error(codes.Unauthenticated, "没有对端地址")
	}
	ti, ok := p.AuthInfo.(credentials.TLSInfo)
	if !ok || len(ti.State.PeerCertificates) == 0 {
		return "", onet.Who{}, status.Error(codes.Unauthenticated, "没有客户端证书")
	}
	ap, err := netip.ParseAddrPort(p.Addr.String())
	if err != nil {
		return "", onet.Who{}, status.Error(codes.Unauthenticated, "对端地址不对")
	}
	return ap.Addr().Unmap().String(), onet.Who{UserID: direct.PersonID(ti.State.PeerCertificates[0].Raw)}, nil
}

// admitDirect 核对经公网入口来的请求控制，补齐请求者（名字是对方自报的，弹窗上注明“公网直连”和证书前 8 位）。
// 回错误码时拒绝：DIRECT_PIN_WRONG、PIN_LOCKED。总是允许过的人不看 PIN。
func (n *Node) admitDirect(req *peerpb.ControlRequest, who onet.Who) (admission.Requester, string) {
	n.dir.mu.Lock()
	g := n.dir.guard
	n.dir.mu.Unlock()
	if g == nil {
		return admission.Requester{}, "DIRECT_UNREACHABLE" // 刚关掉，入口还没停下来
	}
	if !n.o.Always.Has(who.UserID) {
		if code := g.Check(req.Pin, n.o.Clock.Now()); code != "" {
			n.o.Log.Info("公网直连请求没过 PIN", "code", code)
			return admission.Requester{}, code
		}
	}
	name := cleanName(req.RequesterName, "公网直连的人")
	return admission.Requester{Person: admission.PersonID(who.UserID), Name: name,
		Login:  "公网直连（证书 " + strings.TrimPrefix(who.UserID, "direct:")[:8] + "）",
		Device: cleanName(req.RequesterDevice, "未知电脑"), Direct: true}, ""
}

// cleanName 把对方自报的名字收拾成能放进弹窗、提示条的样子：去掉控制字符和首尾空白，最多 40 个字。
func cleanName(s, fallback string) string {
	s = strings.TrimSpace(strings.Map(func(r rune) rune {
		if unicode.IsControl(r) || r == '‮' || r == '‭' { // 也去掉左右反转符：不让名字倒着显示冒充别人
			return -1
		}
		return r
	}, s))
	if r := []rune(s); len(r) > 40 {
		s = string(r[:40])
	}
	if s == "" {
		return fallback
	}
	return s
}

// ---- 控制端 ----

// connectDirect 是 ipc.Connect 带连接码：解码、握手核对证书，再按组网里的流程发请求、跟到会话结束。
func (n *Node) connectDirect(req *ipcpb.ConnectRequest, stream grpc.ServerStreamingServer[ipcpb.ConnectUpdate]) error {
	refuse := func(code string) error {
		return stream.Send(&ipcpb.ConnectUpdate{Update: &ipcpb.ConnectUpdate_Refused{Refused: &ipcpb.Result{Code: code}}})
	}
	c, err := direct.Parse(req.DirectCode)
	if err != nil {
		return refuse("CODE_INVALID")
	}
	if n.hijacked() {
		return refuse("IN_SESSION")
	}
	addr := netip.AddrPortFrom(c.Addr, c.Port).String()
	if n.controlledFrom(addr) {
		return refuse("MUTUAL_CONTROL")
	}
	cfg, err := direct.ClientConfig(n.o.Identity.CertPEM, n.o.Identity.KeyPEM, c.FP)
	if err != nil {
		n.o.Log.Error("公网直连的证书用不了", "err", err)
		return refuse("INTERNAL")
	}
	// 先握一次手：证书对不上、根本连不进来，在发请求前就说清楚，不让人等 60 秒的允许弹窗超时
	pre, err := tls.DialWithDialer(&stdnet.Dialer{Timeout: directPreflight}, "tcp", addr, cfg)
	switch {
	case errors.Is(err, direct.ErrCertMismatch):
		n.o.Log.Warn("公网直连对方的证书和连接码对不上")
		return refuse("CERT_MISMATCH")
	case err != nil:
		n.o.Log.Info("公网直连连不上对方", "err", err)
		return refuse("DIRECT_UNREACHABLE")
	}
	_ = pre.Close()
	n.mu.Lock()
	if n.directPeers == nil {
		n.directPeers = map[string]*tls.Config{}
	}
	n.directPeers[addr] = cfg
	n.mu.Unlock()
	if rid, g, cur := n.sessionTo(addr); cur != nil {
		return n.rejoin(stream, rid, g, cur)
	}
	self := n.o.Net.State().Self
	name := self.UserName
	if name == "" {
		name = self.Name
	}
	rid := randomID()
	o := &outgoing{addr: addr, direct: true, clip: make(chan *ipcpb.ClipboardText, 4), file: make(chan *ipcpb.FileChunk),
		want: make(chan *ipcpb.FileRequest, 8), peerList: make(chan *ipcpb.FileOffers, 1), playing: true,
		poke: make(chan struct{}, 1), done: make(chan struct{})}
	n.mu.Lock()
	n.outgoing[rid] = o
	n.mu.Unlock()
	defer n.dropOutgoing(rid, o)
	return n.follow(stream, rid, o, &peerpb.ControlRequest{RequestId: rid, DisplayIndex: req.DisplayIndex,
		StreamClientCertSha256: req.StreamClientCertSha256, Pin: req.Pin, RequesterName: name, RequesterDevice: self.Name})
}

// directDial 是 dialPeer 对连接码里那个地址的拨法：TLS 直接拨，不经组网。
func (n *Node) directDial(addr string) (*grpc.ClientConn, bool, error) {
	n.mu.Lock()
	cfg := n.directPeers[addr]
	n.mu.Unlock()
	if cfg == nil {
		return nil, false, nil
	}
	conn, err := grpc.NewClient("passthrough:///"+addr, append(peerDialOptions(), grpc.WithTransportCredentials(credentials.NewTLS(cfg)),
		grpc.WithKeepaliveParams(keepalive.ClientParameters{Time: timing.PeerKeepalive, Timeout: timing.PeerKeepaliveTimeout}))...)
	return conn, true, err
}

// directSessionLocked：本机此刻的被控会话是经公网直连来的。调用方持有 mu。
func (n *Node) directSessionLocked() bool {
	cur, ok := n.adm.Session()
	return ok && cur.From.Direct
}
