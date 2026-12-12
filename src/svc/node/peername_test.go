// 设备间协议新旧名字互通的测试（specs/004 T-R404-1～3）：新版本连旧版本、旧版本连新版本，一问一答和流都要通。
package node

import (
	"context"
	stdnet "net"
	"testing"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/credentials/insecure"

	"meridiandesk/svc/protocol/peerpb"
)

type stubPeer struct {
	peerpb.UnimplementedPeerServer
}

func (stubPeer) Hello(context.Context, *peerpb.HelloRequest) (*peerpb.HelloReply, error) {
	return &peerpb.HelloReply{}, nil
}

func (stubPeer) WatchStatus(_ *peerpb.GetStatusRequest, s grpc.ServerStreamingServer[peerpb.Status]) error {
	return s.Send(&peerpb.Status{})
}

// startPeer 起一个只用 register 注册服务的服务端：旧版本只有旧名字，新版本两个都有。
func startPeer(t *testing.T, register func(*grpc.Server)) string {
	ln, err := stdnet.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatal(err)
	}
	srv := grpc.NewServer()
	register(srv)
	go func() { _ = srv.Serve(ln) }()
	t.Cleanup(srv.Stop)
	return ln.Addr().String()
}

func legacyOnly(s *grpc.Server) {
	d := peerpb.Peer_ServiceDesc
	d.ServiceName = legacyPeerName
	s.RegisterService(&d, stubPeer{})
}

func callBoth(t *testing.T, conn *grpc.ClientConn) {
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	c := peerpb.NewPeerClient(conn)
	if _, err := c.Hello(ctx, &peerpb.HelloRequest{}); err != nil {
		t.Fatalf("Hello: %v", err)
	}
	st, err := c.WatchStatus(ctx, &peerpb.GetStatusRequest{})
	if err != nil {
		t.Fatalf("WatchStatus: %v", err)
	}
	if _, err := st.Recv(); err != nil {
		t.Fatalf("WatchStatus Recv: %v", err)
	}
}

// T-R404-1：新版本连旧版本（只认旧名字）
func TestPeerNewClientOldServer(t *testing.T) {
	addr := startPeer(t, legacyOnly)
	conn, err := grpc.NewClient("passthrough:///"+addr, append(peerDialOptions(), grpc.WithTransportCredentials(insecure.NewCredentials()))...)
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	callBoth(t, conn)
}

// T-R404-1 的流先于一问一答：第一次调用就是流（重连时会这样），也要换到旧名字
func TestPeerNewClientOldServerStreamFirst(t *testing.T) {
	addr := startPeer(t, legacyOnly)
	conn, err := grpc.NewClient("passthrough:///"+addr, append(peerDialOptions(), grpc.WithTransportCredentials(insecure.NewCredentials()))...)
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	st, err := peerpb.NewPeerClient(conn).WatchStatus(ctx, &peerpb.GetStatusRequest{})
	if err != nil {
		t.Fatal(err)
	}
	if _, err := st.Recv(); err != nil {
		t.Fatalf("WatchStatus Recv: %v", err)
	}
}

// T-R404-2：旧版本连新版本：旧客户端只会用旧名字调
func TestPeerOldClientNewServer(t *testing.T) {
	addr := startPeer(t, func(s *grpc.Server) { registerPeer(s, stubPeer{}) })
	conn, err := grpc.NewClient("passthrough:///"+addr, grpc.WithTransportCredentials(insecure.NewCredentials()),
		grpc.WithChainUnaryInterceptor(func(ctx context.Context, m string, req, reply any, cc *grpc.ClientConn, inv grpc.UnaryInvoker, o ...grpc.CallOption) error {
			return inv(ctx, legacyMethod(m), req, reply, cc, o...)
		}),
		grpc.WithChainStreamInterceptor(func(ctx context.Context, d *grpc.StreamDesc, cc *grpc.ClientConn, m string, s grpc.Streamer, o ...grpc.CallOption) (grpc.ClientStream, error) {
			return s(ctx, d, cc, legacyMethod(m), o...)
		}))
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	callBoth(t, conn)
}

// T-R404-3：公网直连的白名单按新名字写，旧名字的路径换算后同样认得
func TestPeerMethodNormalizes(t *testing.T) {
	if !directMethods[peerMethod("/onedesk.peer.v1.Peer/Hello")] || !directMethods[peerMethod(peerpb.Peer_Hello_FullMethodName)] {
		t.Fatal("旧名字的 Hello 没认出来")
	}
	if peerMethod("/meridiandesk.ipc.v1.MeridianDesk/Login") != "/meridiandesk.ipc.v1.MeridianDesk/Login" {
		t.Fatal("别的协议不该改")
	}
}
