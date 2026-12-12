// 设备间协议的新旧两个名字（specs/004 R-404）：0.1.34 起协议包名从 onedesk.peer.v1 改成 meridiandesk.peer.v1。
// 用户的电脑不会同时升级，新旧版本要能互连：服务端两个名字都接；客户端先用新名字，对方是旧版本（回 Unimplemented）时
// 换旧名字重调，并记住这条连接只认旧名字。消息本身的编码和包名无关，只有方法路径带包名。
// 所有电脑都升到 0.1.34 以后，可以删掉旧名字（删之前要确认没有旧版本在用）。
package node

import (
	"context"
	"strings"
	"sync"
	"sync/atomic"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/metadata"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/protocol/peerpb"
)

const (
	peerPrefix       = "/" + "meridiandesk.peer.v1.Peer" + "/"
	legacyPeerName   = "onedesk.peer.v1.Peer"
	legacyPeerPrefix = "/" + legacyPeerName + "/"
)

// registerPeer 在 s 上注册设备间协议，新名字和旧名字指向同一个实现。
func registerPeer(s *grpc.Server, impl peerpb.PeerServer) {
	peerpb.RegisterPeerServer(s, impl)
	legacy := peerpb.Peer_ServiceDesc
	legacy.ServiceName = legacyPeerName
	s.RegisterService(&legacy, impl)
}

// peerMethod 把旧名字的方法路径换成新名字的，服务端按方法名判断的地方（公网直连的白名单）用它，免得旧版本被挡在外面。
func peerMethod(full string) string {
	if rest, ok := strings.CutPrefix(full, legacyPeerPrefix); ok {
		return peerPrefix + rest
	}
	return full
}

func legacyMethod(full string) string {
	if rest, ok := strings.CutPrefix(full, peerPrefix); ok {
		return legacyPeerPrefix + rest
	}
	return full
}

// peerDialOptions 给一条连接装上“对方不认新名字就换旧名字”的拦截器。每条连接一份状态，连接关了就跟着回收。
func peerDialOptions() []grpc.DialOption {
	var legacy atomic.Bool
	unary := func(ctx context.Context, method string, req, reply any, cc *grpc.ClientConn, invoke grpc.UnaryInvoker, opts ...grpc.CallOption) error {
		if legacy.Load() {
			return invoke(ctx, legacyMethod(method), req, reply, cc, opts...)
		}
		err := invoke(ctx, method, req, reply, cc, opts...)
		if status.Code(err) != codes.Unimplemented || legacyMethod(method) == method {
			return err
		}
		if err2 := invoke(ctx, legacyMethod(method), req, reply, cc, opts...); status.Code(err2) != codes.Unimplemented {
			legacy.Store(true)
			return err2
		}
		return err
	}
	stream := func(ctx context.Context, desc *grpc.StreamDesc, cc *grpc.ClientConn, method string, open grpc.Streamer, opts ...grpc.CallOption) (grpc.ClientStream, error) {
		if legacy.Load() {
			return open(ctx, desc, cc, legacyMethod(method), opts...)
		}
		cs, err := open(ctx, desc, cc, method, opts...)
		// 设备间协议的流都是“发一条请求、收一串回复”：要重开时把那一条请求重发一遍就行
		if err != nil || desc.ClientStreams || legacyMethod(method) == method {
			return cs, err
		}
		return &fallbackStream{ClientStream: cs, reopen: func() (grpc.ClientStream, error) {
			return open(ctx, desc, cc, legacyMethod(method), opts...)
		}, legacy: &legacy}, nil
	}
	return []grpc.DialOption{grpc.WithChainUnaryInterceptor(unary), grpc.WithChainStreamInterceptor(stream)}
}

// fallbackStream 在第一次收回复时发现对方不认新名字（Unimplemented），用旧名字重开流、重发请求。
type fallbackStream struct {
	grpc.ClientStream
	reopen func() (grpc.ClientStream, error)
	legacy *atomic.Bool

	mu       sync.Mutex
	sent     []any
	closed   bool
	received bool
}

func (s *fallbackStream) SendMsg(m any) error {
	s.mu.Lock()
	s.sent = append(s.sent, m)
	cs := s.ClientStream
	s.mu.Unlock()
	return cs.SendMsg(m)
}

func (s *fallbackStream) CloseSend() error {
	s.mu.Lock()
	s.closed = true
	cs := s.ClientStream
	s.mu.Unlock()
	return cs.CloseSend()
}

func (s *fallbackStream) Header() (metadata.MD, error) {
	s.mu.Lock()
	cs := s.ClientStream
	s.mu.Unlock()
	return cs.Header()
}

func (s *fallbackStream) RecvMsg(m any) error {
	s.mu.Lock()
	cs, first := s.ClientStream, !s.received
	s.received = true
	s.mu.Unlock()
	err := cs.RecvMsg(m)
	if !first || status.Code(err) != codes.Unimplemented {
		return err
	}
	old, err2 := s.reopen()
	if err2 != nil {
		return err
	}
	s.mu.Lock()
	sent, closed := s.sent, s.closed
	s.mu.Unlock()
	for _, msg := range sent {
		if e := old.SendMsg(msg); e != nil {
			return e
		}
	}
	if closed {
		if e := old.CloseSend(); e != nil {
			return e
		}
	}
	if err2 = old.RecvMsg(m); status.Code(err2) == codes.Unimplemented {
		return err
	}
	s.mu.Lock()
	s.ClientStream = old
	s.mu.Unlock()
	s.legacy.Store(true)
	return err2
}
