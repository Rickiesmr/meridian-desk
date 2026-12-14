// 退出组网登录（R-042）：危险操作只接受控制台会话的主界面（单向门 U-7）；成功时真的调组网的 Logout。
package node

import (
	"context"
	"io"
	"log/slog"
	"testing"

	"google.golang.org/grpc/credentials/insecure"
	"google.golang.org/grpc/peer"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/protocol/ipcpb"
)

type logoutNet struct {
	stubNet
	calls int
}

func (l *logoutNet) Logout(context.Context) error { l.calls++; return nil }

func TestLogoutConsoleOnly(t *testing.T) {
	net := &logoutNet{}
	n := &Node{o: Options{LocalCreds: insecure.NewCredentials(), Net: net, Log: slog.New(slog.NewTextHandler(io.Discard, nil))}, adm: admission.New(admission.Options{})}
	s := &ipcServer{n: n}
	call := func(agent bool) *ipcpb.Result {
		r, err := s.Logout(peer.NewContext(context.Background(), &peer.Peer{AuthInfo: fakeCaller{agent: agent}}), &ipcpb.Empty{})
		if err != nil {
			t.Fatal(err)
		}
		return r
	}
	if r := call(false); r.Code != "CONSOLE_ONLY" || net.calls != 0 {
		t.Fatalf("别的会话、别的程序：应回 CONSOLE_ONLY 且不退出，得到 %v，退出 %d 次", r, net.calls)
	}
	if r := call(true); r.Code != "" || net.calls != 1 {
		t.Fatalf("控制台会话的主界面：应退出成功，得到 %v，退出 %d 次", r, net.calls)
	}
}
