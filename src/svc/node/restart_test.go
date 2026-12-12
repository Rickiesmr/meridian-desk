// 托盘菜单「重启」（ipc.RestartService，2026-12-11 用户要求）：只认控制台会话里的后台模式，重启前主窗口开着时留标记。
package node

import (
	"context"
	"io"
	"log/slog"
	"testing"
	"time"

	"google.golang.org/grpc/credentials/insecure"
	"google.golang.org/grpc/peer"

	"meridiandesk/svc/protocol/ipcpb"
)

func callerCtx(agent bool) context.Context {
	return peer.NewContext(context.Background(), &peer.Peer{AuthInfo: fakeCaller{agent: agent}})
}

// TestRestartOnlyFromConsoleAgent：别的程序回 PERMISSION_DENIED 且不重启；后台模式回成功、随后重启并带上 reopen_ui。
func TestRestartOnlyFromConsoleAgent(t *testing.T) {
	got := make(chan bool, 1)
	n := &Node{o: Options{LocalCreds: insecure.NewCredentials(), Log: slog.New(slog.NewTextHandler(io.Discard, nil)),
		Restart: func(reopen bool) { got <- reopen }}}
	s := &ipcServer{n: n}
	if r, _ := s.RestartService(callerCtx(false), &ipcpb.RestartRequest{}); r.Code != "PERMISSION_DENIED" {
		t.Fatalf("别的程序要求重启：回 %q", r.Code)
	}
	if r, _ := s.RestartService(callerCtx(true), &ipcpb.RestartRequest{ReopenUi: true}); r.Code != "" {
		t.Fatalf("后台模式要求重启：回 %q", r.Code)
	}
	select {
	case reopen := <-got:
		if !reopen {
			t.Fatal("没带上“重启后打开主界面”")
		}
	case <-time.After(3 * time.Second):
		t.Fatal("回了成功却没重启")
	}
	select {
	case <-got:
		t.Fatal("被拒的那次也重启了")
	default:
	}
}

// TestRestartUnavailableWithoutRestarter：这个构建不能自己重启时回 UNAVAILABLE。
func TestRestartUnavailableWithoutRestarter(t *testing.T) {
	n := &Node{o: Options{InsecureLocal: true, Log: slog.New(slog.NewTextHandler(io.Discard, nil))}}
	if r, _ := (&ipcServer{n: n}).RestartService(context.Background(), &ipcpb.RestartRequest{}); r.Code != "UNAVAILABLE" {
		t.Fatalf("回 %q", r.Code)
	}
}

// TestReopenMarkOnce：标记只生效一次。
func TestReopenMarkOnce(t *testing.T) {
	dir := t.TempDir()
	if TakeReopenMark(dir) {
		t.Fatal("没留标记也说要打开")
	}
	WriteReopenMark(dir)
	if !TakeReopenMark(dir) || TakeReopenMark(dir) {
		t.Fatal("标记应当正好生效一次")
	}
}
