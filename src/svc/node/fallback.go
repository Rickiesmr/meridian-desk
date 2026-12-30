// 兜底远程桌面（R-010，K-08）：被控端按矩阵回答“怎么连”（peer.FallbackPlan），控制端转给主界面（ipc.FallbackPlan），
// 主界面再按结果调起系统远程桌面、屏幕共享或内置查看器。防火墙只放行本人其他电脑在 guard 里做（FirewallFor）。
package node

import (
	"context"
	"strings"

	"google.golang.org/genproto/googleapis/rpc/errdetails"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/guard"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

// WindowsAppURL 是微软 Windows App 在 Mac App Store 的页面（原“Microsoft Remote Desktop”，同一个编号）。
// Mac 控制 Win 专业版时要另装它（R-001 例外、R-010 矩阵）。
const WindowsAppURL = "https://apps.apple.com/app/windows-app/id1295203466"

// fallbackPlan 是 R-010 的矩阵：controllerOS 是控制端系统（mac 以外都按 Windows 算，iPhone 不走兜底），
// edition、enabled、addr 是本机（被控端）的系统版本类别、兜底开关和组网地址。
// “不支持”先于“未开启”：家庭版开了也没用，说清原因比让用户去开一个开不起来的开关好。
func fallbackPlan(controllerOS, edition string, enabled bool, addr string) *peerpb.FallbackPlanReply {
	r := &peerpb.FallbackPlanReply{Address: addr}
	switch {
	case !guard.FallbackSupported(edition):
		return &peerpb.FallbackPlanReply{Kind: peerpb.FallbackKind_FALLBACK_KIND_UNSUPPORTED}
	case !enabled:
		return &peerpb.FallbackPlanReply{Kind: peerpb.FallbackKind_FALLBACK_KIND_OFF}
	case edition == guard.EditionMac && controllerOS == "mac":
		r.Kind = peerpb.FallbackKind_FALLBACK_KIND_MAC_SCREEN_SHARING
	case edition == guard.EditionMac:
		r.Kind = peerpb.FallbackKind_FALLBACK_KIND_BUILTIN_VNC // D-12
	case controllerOS == "mac":
		r.Kind, r.InstallUrl = peerpb.FallbackKind_FALLBACK_KIND_NEED_WINDOWS_APP, WindowsAppURL
	default:
		r.Kind = peerpb.FallbackKind_FALLBACK_KIND_MSTSC
	}
	return r
}

// FallbackPlan 回答本机的兜底远程桌面怎么连。只接受和本机同一用户编号的电脑（R-006 第 6 条）：
// 被分享人回 PERMISSION_DENIED，看不到本机开没开、组网地址是什么。
func (s *peerServer) FallbackPlan(ctx context.Context, req *peerpb.FallbackPlanRequest) (*peerpb.FallbackPlanReply, error) {
	_, who, err := s.caller(ctx)
	if err != nil {
		return nil, err
	}
	n := s.n
	self := n.o.Net.State().Self
	if who.UserID == "" || who.UserID != self.UserID {
		n.o.Log.Warn("拒绝别人问兜底远程桌面", "user", who.UserID)
		return nil, peerErr(codes.PermissionDenied, "PERMISSION_DENIED")
	}
	n.mu.Lock()
	enabled := n.settings.FallbackDesktop
	n.mu.Unlock()
	return fallbackPlan(req.ControllerOs, n.guard.Snapshot().Edition, enabled, self.Addr), nil
}

// FallbackPlan 问一台电脑的兜底远程桌面怎么连（主界面点“用兜底远程桌面连接”）。
// 本机正被非本人控制时回 IN_SESSION（跳板限制，单向门 U-10）。
func (s *ipcServer) FallbackPlan(ctx context.Context, r *ipcpb.DeviceRef) (*ipcpb.FallbackPlanReply, error) {
	if s.n.hijacked() {
		return &ipcpb.FallbackPlanReply{Code: "IN_SESSION"}, nil
	}
	p, ok := s.n.peerByDevice(r.Id)
	if !ok {
		return &ipcpb.FallbackPlanReply{Code: "UNAVAILABLE"}, nil
	}
	if s.n.controlledFrom(p.node.Addr) {
		return &ipcpb.FallbackPlanReply{Code: "MUTUAL_CONTROL"}, nil // 它正在控制本机，远程桌面也不能反过来开（node/mutual.go）
	}
	conn, err := s.n.dialPeer(p.node.Addr)
	if err != nil {
		return &ipcpb.FallbackPlanReply{Code: "UNAVAILABLE"}, nil
	}
	defer conn.Close()
	plan, err := peerpb.NewPeerClient(conn).FallbackPlan(ctx, &peerpb.FallbackPlanRequest{ControllerOs: s.n.o.OS})
	if err != nil {
		return &ipcpb.FallbackPlanReply{Code: peerErrCode(err)}, nil
	}
	return &ipcpb.FallbackPlanReply{Kind: strings.ToLower(strings.TrimPrefix(plan.Kind.String(), "FALLBACK_KIND_")),
		Address: plan.Address, InstallUrl: plan.InstallUrl}, nil
}

// peerErr 是设备间协议一元调用的错误：错误码放在 google.rpc.ErrorInfo.reason（errors.md「怎么带」）。
func peerErr(c codes.Code, reason string) error {
	st, err := status.New(c, reason).WithDetails(&errdetails.ErrorInfo{Reason: reason, Domain: "meridiandesk"})
	if err != nil {
		return status.Error(c, reason)
	}
	return st.Err()
}

// peerErrCode 取出 peerErr 带的错误码；不是对方给的（连接断了、超时）回 UNAVAILABLE。
func peerErrCode(err error) string {
	for _, d := range status.Convert(err).Details() {
		if e, ok := d.(*errdetails.ErrorInfo); ok && e.Reason != "" {
			return e.Reason
		}
	}
	return "UNAVAILABLE"
}

// ownPeerAddrs 是组网里本人其他电脑的组网地址（同一用户编号、不含本机），兜底端口只放行它们（单向门 U-5）。
// 离线的也算：地址不变，等它上线时规则已经在了，不用等下一次组网状态变化。
func (n *Node) ownPeerAddrs() []string {
	st := n.o.Net.State()
	var out []string
	for _, p := range st.Peers {
		if p.UserID == st.Self.UserID && p.UserID != "" && p.Addr != "" && p.ID != st.Self.ID {
			out = append(out, p.Addr)
		}
	}
	return out
}

// applyFirewall 在组网状态变化后按最新的本人电脑名单重算防火墙（本人新加了一台电脑，兜底端口要放行它）。
// 系统状态和设置的变化走 SystemChanged，那里也会重算。
func (n *Node) applyFirewall() {
	n.mu.Lock()
	s := n.settings
	n.mu.Unlock()
	if err := n.guard.Apply(s, n.ownPeerAddrs()); err != nil {
		n.o.Log.Warn("调整防睡眠或防火墙出错", "err", err)
	}
}
