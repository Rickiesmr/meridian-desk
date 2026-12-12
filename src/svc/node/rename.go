// 改电脑名（R-027，2026-12-11 用户提出）：名字就是组网里的机器名（tailscaled 的 Hostname），改了别的电脑和
// Tailscale 后台都看得到，不另存一份本地备注。本机直接改；“我的电脑”里的别的电脑经设备间协议请它自己改，
// 只认同一用户编号（和远程重启同一条规则）；“分享给我的”电脑是别人账号的，对方回 PERMISSION_DENIED。
package node

import (
	"context"
	"strings"
	"unicode/utf8"

	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

// maxNameRunes 是名字上限：Tailscale 机器名按 DNS 标签截到 63 个字符，再长后台显示和别的电脑上就对不上了。
const maxNameRunes = 63

// renameSince 是第一个能被改名的版本（R-027 随 0.1.6 发）。
const renameSince = "0.1.6"

// checkName 去掉前后空白，返回能用的名字；不能用时返回错误码（errors.md：NAME_EMPTY、NAME_TOO_LONG）。
func checkName(name string) (string, string) {
	name = strings.TrimSpace(name)
	switch {
	case name == "":
		return "", "NAME_EMPTY"
	case utf8.RuneCountInString(name) > maxNameRunes:
		return "", "NAME_TOO_LONG"
	}
	return name, ""
}

// setOwnName 改本机在组网里的名字，成功后推一次设备列表（本机那行马上变）。
func (n *Node) setOwnName(ctx context.Context, raw string) string {
	name, code := checkName(raw)
	if code != "" {
		return code
	}
	if err := n.o.Net.SetName(ctx, name); err != nil {
		n.o.Log.Warn("改组网机器名失败", "err", err)
		return "INTERNAL"
	}
	n.o.Log.Info("电脑名已改", "name", name)
	n.pushDevices()
	return ""
}

// RenameDevice 见 ipc.proto。本机正被非本人控制时回 IN_SESSION（跳板限制，单向门 U-10：别人不能借本机改我别的电脑）。
func (s *ipcServer) RenameDevice(ctx context.Context, r *ipcpb.RenameDeviceRequest) (*ipcpb.Result, error) {
	if s.n.hijacked() {
		return &ipcpb.Result{Code: "IN_SESSION"}, nil
	}
	if r.Id == s.n.o.InstallID {
		return &ipcpb.Result{Code: s.n.setOwnName(ctx, r.Name)}, nil
	}
	if _, code := checkName(r.Name); code != "" {
		return &ipcpb.Result{Code: code}, nil // 不合格的名字不用发出去问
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
	ack, err := peerpb.NewPeerClient(conn).Rename(ctx, &peerpb.RenameRequest{Name: r.Name})
	if status.Code(err) == codes.Unimplemented {
		// 对方还是改名出现之前的版本：说清要升级，别让人以为网络断了
		return &ipcpb.Result{Code: "VERSION_TOO_OLD", Detail: renameSince}, nil
	}
	if err != nil {
		return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	return &ipcpb.Result{Code: ack.Code}, nil
}

// Rename 见 peer.proto：只接受和本机同一用户编号的电脑。
func (s *peerServer) Rename(ctx context.Context, r *peerpb.RenameRequest) (*peerpb.Ack, error) {
	_, who, err := s.caller(ctx)
	if err != nil {
		return nil, err
	}
	if who.UserID == "" || who.UserID != s.n.o.Net.State().Self.UserID {
		s.n.o.Log.Warn("拒绝别人改本机名字", "user", who.UserID)
		return &peerpb.Ack{Code: "PERMISSION_DENIED"}, nil
	}
	return &peerpb.Ack{Code: s.n.setOwnName(ctx, r.Name)}, nil
}
