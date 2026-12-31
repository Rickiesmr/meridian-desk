// 第一次见到的电脑，握手没一次成也要再试（specs/001 bugfix.md 2026-12-31“新电脑一直不出现在列表里”）。
package node

import (
	"context"
	"testing"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/clock"
	"meridiandesk/svc/protocol/peerpb"
)

// lateNetPeer 头几次握手回“不认识”：它的组网状态比我们晚一步。
type lateNetPeer struct {
	flakyPeer
	refuse *int
}

func (p lateNetPeer) Hello(ctx context.Context, r *peerpb.HelloRequest) (*peerpb.HelloReply, error) {
	if *p.refuse > 0 {
		*p.refuse--
		return nil, status.Error(codes.PermissionDenied, "WhoIs 不认识对端")
	}
	return p.flakyPeer.Hello(ctx, r)
}

func TestStrangerThatDoesNotKnowUsYetIsAskedAgain(t *testing.T) {
	down, refuse := false, 2
	addr := startPeer(t, func(s *grpc.Server) {
		peerpb.RegisterPeerServer(s, lateNetPeer{flakyPeer{down: &down}, &refuse})
	})
	n, _ := listNode(t, homeNode())
	n.o.Net = &dialNet{stubNet: *n.o.Net.(*stubNet), addr: addr}
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	n.hello(ctx, homeNode())
	if l := n.deviceList().Devices; len(l) != 2 || l[1].Label != "" {
		t.Errorf("对方回了话、只是还不认识我们：等一下再问就该出现，现在是 %v", l)
	}
}

// 连都没连上的陌生电脑（刚登录、服务还没听端口）过一会儿再试；一直不应的（iPhone、NAS）几分钟后不再试。
func TestSilentStrangerIsRetriedForAWhile(t *testing.T) {
	n, clk := listNode(t, homeNode())
	n.hello(context.Background(), homeNode()) // stubNet 拨不通
	if !n.anySilent() {
		t.Error("第一次没连上，过一会儿要再试")
	}
	if l := n.deviceList().Devices; len(l) != 1 {
		t.Errorf("不知道装没装本软件，先不显示：%v", l)
	}
	retryAt(clk, strangerRetry+time.Second)
	n.hello(context.Background(), homeNode())
	if n.anySilent() {
		t.Error("一直不应的多半没装本软件，不再试")
	}
}

func retryAt(c *clock.Fake, d time.Duration) { c.Set(listT0.Add(d)) }
