// 自动更新在 node 里的部分（R-014，K-12）：“可以更新”通知的拼法；应用更新只给控制台会话的主界面（单向门 U-7）。
package node

import (
	"context"
	"os"
	"testing"

	"google.golang.org/grpc/credentials/insecure"
	"google.golang.org/grpc/peer"

	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/update"
)

func TestUpdateNoticeJoinsNotes(t *testing.T) {
	for notes, want := range map[string]string{
		"":                    "有新版本。更新后设置、配对、分享和系统授权都会保留。到本机设置里点「更新」。",
		"修好了画面偏移。":            "新版本：修好了画面偏移。更新后设置、配对、分享和系统授权都会保留。到本机设置里点「更新」。",
		"Fixed display shift": "新版本：Fixed display shift 更新后设置、配对、分享和系统授权都会保留。到本机设置里点「更新」。",
	} {
		got := updateNotice(&update.Manifest{Version: "0.2.0", Notes: notes})
		if got.Text != want || got.Kind != "update" || got.Title != "一体远控 0.2.0 可以更新" {
			t.Errorf("notes %q: got %q / %q", notes, got.Title, got.Text)
		}
	}
}

func TestApplyUpdateConsoleOnly(t *testing.T) {
	installed := false
	u, err := update.New(update.Options{ManifestURL: "https://example.invalid/update.json", Current: "0.1.0", OS: "win",
		Install: func(string, *os.File, string) error { installed = true; return nil }})
	if err != nil {
		t.Fatal(err)
	}
	s := &ipcServer{n: &Node{o: Options{LocalCreds: insecure.NewCredentials(), Updater: u}}}
	p := &peer.Peer{AuthInfo: fakeCaller{agent: false}} // 别的会话里的用户、别的程序
	r, err := s.ApplyUpdate(peer.NewContext(context.Background(), p), &ipcpb.Empty{})
	if err != nil || r.Code != "CONSOLE_ONLY" || installed {
		t.Fatalf("不是控制台会话的主界面：应回 CONSOLE_ONLY 且不安装，得到 %v %v 装了 %v", r, err, installed)
	}
}

// 没查成时 CheckUpdate 要写原因，设置页才不会把“这个包没带自动更新”显示成“已是最新”（2026-12-11 用户反馈）。
func TestCheckUpdateSaysWhyNot(t *testing.T) {
	noKey, err := update.New(update.Options{ManifestURL: "", Current: "0.1.0", OS: "win"}) // 打包时没编进令牌：清单地址为空
	if err != nil {
		t.Fatal(err)
	}
	for name, u := range map[string]*update.Updater{"没有 Updater": nil, "没有清单地址": noKey} {
		s := &ipcServer{n: &Node{o: Options{Updater: u}}}
		r, err := s.CheckUpdate(context.Background(), &ipcpb.Empty{})
		if err != nil || r.Available || r.Code != "UPDATE_DISABLED" {
			t.Errorf("%s：应回 UPDATE_DISABLED，得到 %v %v", name, r, err)
		}
	}
}
