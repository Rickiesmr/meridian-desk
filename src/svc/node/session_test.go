// 会话功能的单元测试（node/session.go）：剪贴板截断（单向门 U-9）、控制端只收会话另一端的剪贴板（威胁模型）。
// 端到端的在 tests/acceptance/test_control.py（T-R007-1～3）。
package node

import (
	"context"
	stdnet "net"
	"strings"
	"testing"
	"unicode/utf8"

	grpcpeer "google.golang.org/grpc/peer"

	onet "meridiandesk/svc/net"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

func TestTruncateUTF8(t *testing.T) {
	if s, cut := truncateUTF8("会议号 123", 100); s != "会议号 123" || cut {
		t.Fatalf("没超限不该截：%q %v", s, cut)
	}
	// “会”占 3 字节：上限落在字符中间时退到字符开头，不产生半个字
	s, cut := truncateUTF8("会议", 4)
	if s != "会" || !cut || !utf8.ValidString(s) {
		t.Fatalf("应截成“会”：%q %v", s, cut)
	}
	big := strings.Repeat("字", ClipboardLimit/3+10)
	s, cut = truncateUTF8(big, ClipboardLimit)
	if !cut || len(s) > ClipboardLimit || !utf8.ValidString(s) || len(s) < ClipboardLimit-3 {
		t.Fatalf("1 MB 截断不对：len=%d cut=%v", len(s), cut)
	}
}

// whoNet 认得所有地址（WhoIs 都是 alice），其余同 stubNet。
type whoNet struct{ stubNet }

func (whoNet) WhoIs(addr string) (onet.Who, error) {
	return onet.Who{UserID: "alice", NodeName: addr}, nil
}

func fromAddr(addr string) context.Context {
	return grpcpeer.NewContext(context.Background(), &grpcpeer.Peer{Addr: &stdnet.TCPAddr{IP: stdnet.ParseIP(addr), Port: 47910}})
}

// 控制端只收自己正在控制的那台发来的剪贴板（威胁模型：往控制端剪贴板塞内容）；放行前、别的电脑发来的、乱序的旧内容都不收。
func TestControllerTakesClipboardOnlyFromControlledPeer(t *testing.T) {
	n, _ := listNode(t)
	n.o.Net = &whoNet{}
	n.outgoing = map[string]*outgoing{"r1": {addr: "100.64.0.2", clip: make(chan *ipcpb.ClipboardText, 4)}}
	s := &peerServer{n: n}
	push := func(from string, seq uint64) string {
		ack, err := s.PushClipboard(fromAddr(from), &peerpb.ClipboardText{Text: "会议号", Seq: seq})
		if err != nil {
			t.Fatal(err)
		}
		return ack.Code
	}
	if c := push("100.64.0.2", 1); c != "NOT_IN_SESSION" {
		t.Fatalf("放行前不该收：%q", c)
	}
	n.outgoing["r1"].granted = true
	if c := push("100.64.0.3", 1); c != "NOT_IN_SESSION" {
		t.Fatalf("别的电脑发来的不该收：%q", c)
	}
	if c := push("100.64.0.2", 5); c != "" {
		t.Fatalf("正在控制的那台发来的要收：%q", c)
	}
	if got := <-n.outgoing["r1"].clip; got.Text != "会议号" || got.RequestId != "r1" {
		t.Fatalf("转给主界面的不对：%v", got)
	}
	push("100.64.0.2", 4) // 乱序到达的旧内容
	if len(n.outgoing["r1"].clip) != 0 {
		t.Fatal("旧序号的内容不该再转给主界面")
	}
	big := strings.Repeat("a", ClipboardLimit+1)
	if ack, _ := s.PushClipboard(fromAddr("100.64.0.2"), &peerpb.ClipboardText{Text: big, Seq: 9}); ack.Code != "TOO_LARGE" {
		t.Fatalf("超过 1 MB 的不该写入：%q", ack.Code)
	}
}
