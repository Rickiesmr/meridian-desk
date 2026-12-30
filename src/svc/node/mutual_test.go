// 两台电脑不能互相控制（bugfix.md 2026-12-31）：甲正控制乙时，乙这边点连接、乙发来请求都要挡住，会话结束后恢复。
package node

import (
	"context"
	"testing"
	"time"

	"google.golang.org/grpc"

	"meridiandesk/svc/admission"
	onet "meridiandesk/svc/net"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

const homeAddr, homeOtherAddr = "100.64.0.8", "100.64.0.9"

// controlledBy 让 addr 那台电脑正在控制 n。
func controlledBy(t *testing.T, n *Node, addr string) {
	t.Helper()
	n.settings.AllowControl = true
	n.adm = admission.New(admission.Options{AllowControl: true, NewToken: newToken})
	n.handle(admission.Requested{Request: admission.Request{ID: "r1", FP: "fp", Addr: admission.Addr(addr),
		From: admission.Requester{Person: "alice", Name: "alice", Device: "家里电脑", Owner: true}}, Now: listT0})
	n.handle(admission.BannerShown{ID: "r1", Seq: 1, Now: listT0})
	if n.adm.Mode() != admission.InSession {
		t.Fatalf("前提：会话该建立了，现在是 %v", n.adm.Mode())
	}
}

func homeNode() onet.Node {
	return onet.Node{ID: "n-home", Name: "家里电脑", UserID: "alice", Addr: homeAddr, Online: true}
}

func TestControlledCannotControlBack(t *testing.T) {
	for name, from := range map[string]string{"同一个地址": homeAddr, "那台电脑的另一个节点": homeOtherAddr} {
		t.Run(name, func(t *testing.T) {
			other := onet.Node{ID: "n-other", Name: "别的电脑", UserID: "alice", Addr: "100.64.0.20", Online: true}
			n, _ := listNode(t, homeNode(), other)
			n.addLive(homeNode(), "i-home")
			n.addLive(other, "i-other")
			n.noteCaller(homeOtherAddr, "i-home") // 装着官方 Tailscale 的 Mac 从官方那个地址连出来
			controlledBy(t, n, from)

			got := map[string]*ipcpb.Device{}
			for _, d := range n.deviceList().Devices {
				got[d.Id] = d
			}
			if d := got["i-home"]; d.Label != "controlling_me" || d.CanConnect {
				t.Errorf("正在控制本机的那台不能再点连接：%v", d)
			}
			if d := got["i-other"]; d.Label != "" || !d.CanConnect {
				t.Errorf("别的电脑照常能连：%v", d)
			}
			s := &sentTo[ipcpb.ConnectUpdate]{ctx: context.Background(), ch: make(chan *ipcpb.ConnectUpdate, 4)}
			if err := (&ipcServer{n: n}).Connect(&ipcpb.ConnectRequest{DeviceId: "i-home"}, s); err != nil {
				t.Fatal(err)
			}
			if c := (<-s.ch).GetRefused().GetCode(); c != "MUTUAL_CONTROL" {
				t.Errorf("点连接要拒绝：%q", c)
			}
			if r, _ := (&ipcServer{n: n}).FallbackPlan(context.Background(), &ipcpb.DeviceRef{Id: "i-home"}); r.Code != "MUTUAL_CONTROL" {
				t.Errorf("兜底远程桌面也要拒绝：%q", r.Code)
			}

			n.handle(admission.ControllerEnded{ID: "r1", Now: listT0})
			n.handle(admission.Kicked{FP: "fp", Now: listT0})
			for _, d := range n.deviceList().Devices {
				if d.Id == "i-home" && !d.CanConnect {
					t.Errorf("会话结束后要能连：%v", d)
				}
			}
		})
	}
}

func TestControllerRefusesControlBack(t *testing.T) {
	n, _ := listNode(t, homeNode())
	n.addLive(homeNode(), "i-home")
	if n.controllingLocked("100.64.0.77") || n.controllingLocked(homeAddr) {
		t.Fatal("没在控制谁，不该拦")
	}
	n.outgoing = map[string]*outgoing{"x": {addr: homeAddr, granted: true}}
	n.noteCaller(homeOtherAddr, "i-home")
	if !n.controllingLocked(homeAddr) || !n.controllingLocked(homeOtherAddr) {
		t.Error("本机正控制的那台反过来请求，要拦")
	}
	if n.controllingLocked("100.64.0.77") {
		t.Error("别的电脑来控制本机，不拦")
	}
	n.outgoing = map[string]*outgoing{"x": {addr: "[2001:db8::1]:47911", direct: true, granted: true}}
	if !n.controllingLocked("2001:db8::1") {
		t.Error("用连接码连的那台反过来请求，也要拦")
	}
}

// flakyPeer 的状态订阅可以关掉：模拟回包走错网卡、对方软件没在跑。
type flakyPeer struct {
	stubPeer
	down *bool
}

func (flakyPeer) Hello(context.Context, *peerpb.HelloRequest) (*peerpb.HelloReply, error) {
	return &peerpb.HelloReply{InstallId: "i-home", ProtocolVersion: &peerpb.ProtocolVersion{Major: 1}}, nil
}

func (p flakyPeer) WatchStatus(_ *peerpb.GetStatusRequest, s grpc.ServerStreamingServer[peerpb.Status]) error {
	if *p.down {
		return context.DeadlineExceeded
	}
	return s.Send(&peerpb.Status{AllowControl: true, PermissionsOk: true})
}

// TestSilentPeerIsNotShownOnline：组网里在线、但对方一直不回应，不能还显示能连；没握上手的写“连不上”，不写“离线”。
func TestSilentPeerIsNotShownOnline(t *testing.T) {
	oldLost, oldWait := peerLostAfter, watchRetry
	peerLostAfter, watchRetry = 60*time.Millisecond, 10*time.Millisecond
	t.Cleanup(func() { peerLostAfter, watchRetry = oldLost, oldWait })
	down := true
	addr := startPeer(t, func(s *grpc.Server) { peerpb.RegisterPeerServer(s, flakyPeer{down: &down}) })
	n, _ := listNode(t, homeNode())
	net := n.o.Net.(*stubNet)
	n.o.Net = &dialNet{stubNet: *net, addr: addr}
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	n.hello(ctx, homeNode())
	eventually(t, "一直没回应的电脑写连不上", func() bool {
		l := n.deviceList().Devices
		return len(l) == 2 && l[1].Label == "unreachable" && !l[1].CanConnect
	})
	if !n.anySilent() {
		t.Error("要记着过一会儿再试")
	}
}

// knownNet 认得来的人都是本人。
type knownNet struct{ stubNet }

func (knownNet) WhoIs(string) (onet.Who, error) {
	return onet.Who{UserID: "alice", UserName: "alice"}, nil
}

// TestRequestFromControlledIsRefused：对方是不会拦的旧版本，请求真的发过来了，正在控制它的这台自己拒绝，不弹提示条。
func TestRequestFromControlledIsRefused(t *testing.T) {
	n, _ := listNode(t, homeNode())
	n.o.Net = &knownNet{*n.o.Net.(*stubNet)}
	n.settings.AllowControl = true
	n.adm = admission.New(admission.Options{AllowControl: true, NewToken: newToken})
	n.controls = map[admission.RequestID]*control{}
	n.outgoing = map[string]*outgoing{"x": {addr: homeAddr}} // 对方还没放行也算：两边同时点连接
	s := &sentTo[peerpb.ControlUpdate]{ctx: fromAddr(homeAddr), ch: make(chan *peerpb.ControlUpdate, 4)}
	if err := (&peerServer{n: n}).RequestControl(&peerpb.ControlRequest{RequestId: "r9"}, s); err != nil {
		t.Fatal(err)
	}
	if c := (<-s.ch).GetRefused().GetCode(); c != "MUTUAL_CONTROL" {
		t.Errorf("要拒绝：%q", c)
	}
	if n.adm.Mode() != admission.Idle {
		t.Errorf("不该进准入流程：%v", n.adm.Mode())
	}
}
