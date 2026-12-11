// 推流进程 ↔ 组网服务的控制通道服务端（hostctl.proto，单向门 U-2）：开流授权、断开回报、指令下发。
package node

import (
	"context"
	"net/netip"

	"google.golang.org/grpc"

	"onedesk/svc/admission"
	"onedesk/svc/guard"
	"onedesk/svc/protocol/hostctlpb"
)

// hostServer 是给推流进程的控制通道（hostctl.proto）。iPhone 配对（PinRequested、PairingFinished）在 node/pairing.go。
type hostServer struct {
	hostctlpb.UnimplementedHostCtlServer
	n *Node
}

// AuthorizeStream 由准入状态机判定（放行码、会话绑定的指纹和地址，design.md 第 4、5 条）。
func (s *hostServer) AuthorizeStream(_ context.Context, r *hostctlpb.AuthorizeStreamRequest) (*hostctlpb.AuthorizeStreamReply, error) {
	addr := r.ClientAddress
	if a, err := netip.ParseAddr(addr); err == nil {
		addr = a.Unmap().String() // 公网直连（R-036）的 IPv6 地址写法和入口记下的一致：不带方括号、压缩零、IPv4 映射还原
	}
	es := s.n.handle(admission.Authorize{FP: admission.CertFP(r.ClientCertSha256), Addr: admission.Addr(addr),
		Grant: admission.GrantToken(r.GrantToken), Launch: r.IsLaunch, Now: s.n.o.Clock.Now()})
	reply := &hostctlpb.AuthorizeStreamReply{Code: "GRANT_INVALID"}
	for _, e := range es {
		if a, ok := e.(admission.AuthorizeReply); ok {
			reply = &hostctlpb.AuthorizeStreamReply{Allowed: a.Allowed, Code: a.Code, DisplayIndex: a.Display}
		}
	}
	if !reply.Allowed {
		// 已配对 iPhone 没有放行码（它不调 RequestControl），另走一条：node/pairing.go（R-019）
		if p, ok := s.n.phoneAuthorize(r); ok {
			return p, nil
		}
	}
	return reply, nil
}

func (s *hostServer) StreamEnded(_ context.Context, r *hostctlpb.StreamEndedRequest) (*hostctlpb.Empty, error) {
	s.n.handle(admission.StreamEnded{FP: admission.CertFP(r.ClientCertSha256), Now: s.n.o.Clock.Now()})
	return &hostctlpb.Empty{}, nil
}

func (s *hostServer) Kicked(_ context.Context, r *hostctlpb.KickedRequest) (*hostctlpb.Empty, error) {
	s.n.handle(admission.Kicked{FP: admission.CertFP(r.ClientCertSha256), Now: s.n.o.Clock.Now()})
	return &hostctlpb.Empty{}, nil
}

// Commands 推流进程订阅指令。这条流断了推流进程要断开全部客户端（hostctl.proto，第 4 步 F2），那是推流进程的事。
func (s *hostServer) Commands(_ *hostctlpb.Empty, stream grpc.ServerStreamingServer[hostctlpb.HostCommand]) error {
	n := s.n
	n.mu.Lock()
	id, ch := n.cmdSubs.add()
	n.mu.Unlock()
	defer func() { n.mu.Lock(); n.cmdSubs.remove(id); n.mu.Unlock() }()
	return pump(stream.Context(), ch, stream.Send)
}

// GetServerIdentity 把推流服务端证书、私钥、uniqueid 交给推流进程（只在它内存里用，单向门 U-11）。
func (s *hostServer) GetServerIdentity(context.Context, *hostctlpb.Empty) (*hostctlpb.ServerIdentity, error) {
	id := s.n.o.Identity
	return &hostctlpb.ServerIdentity{CertPem: id.CertPEM, KeyPem: id.KeyPEM, UniqueId: id.UniqueID}, nil
}

// ReportPermissions 记下 Mac 推流进程查到的屏幕录制、辅助功能（hostctl.proto）。有变化就推状态，
// 设置页、本机状态和别人列表上的“缺少权限”随即更新，不用重启软件（R-003）。
// 授权后推流进程要不要重启才能真正采集，等实验 E9 在真 Mac 上确认；要的话在这里重启推流进程（K-07 的守护）。
func (s *hostServer) ReportPermissions(_ context.Context, r *hostctlpb.Permissions) (*hostctlpb.Empty, error) {
	if s.n.guard.SetHost(guard.HostPermissions{ScreenRecording: r.ScreenRecording, Accessibility: r.Accessibility}) {
		s.n.o.Log.Info("推流进程回报权限", "screen_recording", r.ScreenRecording, "accessibility", r.Accessibility)
		s.n.pushStatus()
	}
	return &hostctlpb.Empty{}, nil
}
