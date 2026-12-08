// Package node 把组网服务的各模块接成一台电脑上运行的整体（K-01 曳光弹）：执行准入状态机的动作，
// 提供设备间协议（peer）、给主界面的本机接口（ipc）、给推流进程的控制通道（hostctl），并发现其他电脑。
// 规则在各自的包里（admission、net……），这里只接线（specs/001-一体化远控/design.md「接口」「关键流程」）。
//
// 并发：准入事件在 mu 里按到达顺序交给状态机，动作也在 mu 里发出（发到各条流的带缓冲通道，不阻塞），
// 所以动作的先后和事件的先后一致——这是第 4 步模型检查依赖的“单一写入者、先进先出”。
package node

import (
	"context"
	"crypto/rand"
	"encoding/hex"
	"errors"
	"log/slog"
	stdnet "net"
	"strconv"
	"sync"

	"google.golang.org/grpc"
	"google.golang.org/grpc/credentials/insecure"

	"onedesk/svc/admission"
	"onedesk/svc/clock"
	"onedesk/svc/config"
	onet "onedesk/svc/net"
	"onedesk/svc/protocol/hostctlpb"
	"onedesk/svc/protocol/ipcpb"
	"onedesk/svc/protocol/peerpb"
)

// ProtocolMajor、ProtocolMinor 是本版本说的设备间协议版本（peer.proto 文件开头的版本规则）。
const (
	ProtocolMajor = 1
	ProtocolMinor = 0
)

// StreamPort 是推流进程在组网地址上监听的端口（Sunshine 默认 47989，design.md「推流授权」）。
const StreamPort = 47989

// Options 是新建 Node 的参数。
type Options struct {
	Net          onet.Tailnet
	Clock        clock.Clock
	Log          *slog.Logger
	Settings     config.Settings
	SaveSettings func(config.Settings) error
	AppVersion   string
	InstallID    string // 安装编号；同一台电脑的多个节点合成一行（R-004）
	OS           string // win / mac
	OSDisplay    string // 列表第二行的系统版本文字
}

// Node 是一台电脑上的组网服务。
type Node struct {
	o Options

	mu       sync.Mutex
	adm      *admission.Machine
	settings config.Settings
	controls map[admission.RequestID]*control // 被控端：还开着的 RequestControl 流
	hostSubs subs[*ipcpb.HostEvent]           // 后台模式（WatchHost）
	cmdSubs  subs[*hostctlpb.HostCommand]     // 推流进程（Commands）
	statSubs subs[*peerpb.Status]             // 别的电脑（WatchStatus）
	devSubs  subs[*ipcpb.DeviceList]          // 主界面（WatchDevices）
	acctSubs subs[*ipcpb.Account]             // 主界面（WatchAccount）
	peers    map[string]*peerInfo             // 按节点编号：握手过的电脑
	banner   *ipcpb.Banner                    // 当前提示条，后台模式重新订阅时补发
	asks     *ipcpb.AskQueue                  // 当前允许弹窗队列，同上
}

// control 是被控端一条 RequestControl 流。
type control struct {
	ch   chan *peerpb.ControlUpdate
	addr string // 控制端组网地址：CancelRequest、EndSession 只认它
}

// New 返回一台还没开始服务的 Node。
func New(o Options) *Node {
	n := &Node{o: o, settings: o.Settings, controls: map[admission.RequestID]*control{}, peers: map[string]*peerInfo{}}
	n.adm = admission.New(admission.Options{AllowControl: o.Settings.AllowControl, NewToken: newToken})
	return n
}

// Serve 在三个监听上提供服务，直到 ctx 结束：peer 在组网地址上，ipc、hostctl 在本机通道上。
// 本机通道的来源校验（Win 命名管道对端进程、Mac audit token）由发布构建的监听做，这里不管。
func (n *Node) Serve(ctx context.Context, peerLn, ipcLn, hostLn stdnet.Listener) error {
	peerSrv, ipcSrv, hostSrv := grpc.NewServer(), grpc.NewServer(), grpc.NewServer()
	peerpb.RegisterPeerServer(peerSrv, &peerServer{n: n})
	ipcpb.RegisterOnedeskServer(ipcSrv, &ipcServer{n: n})
	hostctlpb.RegisterHostCtlServer(hostSrv, &hostServer{n: n})
	errc := make(chan error, 3)
	go func() { errc <- peerSrv.Serve(peerLn) }()
	go func() { errc <- ipcSrv.Serve(ipcLn) }()
	go func() { errc <- hostSrv.Serve(hostLn) }()
	go n.discover(ctx)
	var err error
	select {
	case <-ctx.Done():
	case err = <-errc:
	}
	peerSrv.Stop()
	ipcSrv.Stop()
	hostSrv.Stop()
	if errors.Is(err, grpc.ErrServerStopped) {
		err = nil
	}
	return err
}

// dialPeer 连另一台电脑的设备间协议。传输是组网（WireGuard 已加密），所以 gRPC 本身不加 TLS（peer.proto 开头）。
func (n *Node) dialPeer(addr string) (*grpc.ClientConn, error) {
	return grpc.NewClient("passthrough:///"+addr,
		grpc.WithTransportCredentials(insecure.NewCredentials()),
		grpc.WithContextDialer(func(ctx context.Context, _ string) (stdnet.Conn, error) {
			return n.o.Net.Dial(ctx, addr, onet.PeerPort)
		}))
}

// newToken 生成放行码：128 位随机数（安全设计：放行码不可猜）。
func newToken() admission.GrantToken { return admission.GrantToken(randomID()) }

func randomID() string {
	b := make([]byte, 16)
	if _, err := rand.Read(b); err != nil {
		panic(err) // 系统随机数坏了，不能继续发放行码
	}
	return hex.EncodeToString(b)
}

func hostPort(addr string, port int) string { return stdnet.JoinHostPort(addr, strconv.Itoa(port)) }

// subs 是一组订阅者。发送不阻塞：某个订阅者的缓冲满了说明它卡住了，丢掉它（关掉它的通道），它会重新订阅。
type subs[T any] struct {
	next int
	m    map[int]chan T
}

func (s *subs[T]) add() (int, chan T) {
	if s.m == nil {
		s.m = map[int]chan T{}
	}
	s.next++
	ch := make(chan T, 64)
	s.m[s.next] = ch
	return s.next, ch
}

func (s *subs[T]) remove(id int) {
	if ch, ok := s.m[id]; ok {
		delete(s.m, id)
		close(ch)
	}
}

func (s *subs[T]) send(v T) {
	for id, ch := range s.m {
		select {
		case ch <- v:
		default:
			s.remove(id)
		}
	}
}
