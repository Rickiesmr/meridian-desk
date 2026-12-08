// 实验 E10 的组网服务替身：同一个 ipc 服务同时开在 Win 命名管道和 AF_UNIX 套接字上，
// 看 C++ 两端（主界面用 QtGrpc、推流进程用 gRPC C++）各自能走哪一种（PROJECT_SNAPSHOT.md、design.md「接口」本机通道）。
// 只实现两个调用：一元调用 GetSettings、服务端流 WatchAccount（hostctl.Commands、ipc.WatchHost 都是这种流）。
package main

import (
	"context"
	"fmt"
	"log"
	stdnet "net"
	"os"
	"path/filepath"
	"time"

	"github.com/tailscale/go-winio"
	"google.golang.org/grpc"
	"google.golang.org/grpc/peer"

	"onedesk/svc/protocol/ipcpb"
)

type srv struct {
	ipcpb.UnimplementedOnedeskServer
	via string
}

func (s *srv) GetSettings(ctx context.Context, _ *ipcpb.Empty) (*ipcpb.Settings, error) {
	p, _ := peer.FromContext(ctx)
	log.Printf("[%s] GetSettings 来自 %v", s.via, p.Addr)
	return &ipcpb.Settings{AllowControl: true}, nil
}

func (s *srv) WatchAccount(_ *ipcpb.Empty, st grpc.ServerStreamingServer[ipcpb.Account]) error {
	log.Printf("[%s] WatchAccount 开始", s.via)
	for i := 1; i <= 3; i++ {
		if err := st.Send(&ipcpb.Account{LoggedIn: true, DisplayName: fmt.Sprintf("e10-%d", i)}); err != nil {
			return err
		}
		time.Sleep(200 * time.Millisecond)
	}
	return nil
}

func serve(via string, ln stdnet.Listener) {
	g := grpc.NewServer()
	ipcpb.RegisterOnedeskServer(g, &srv{via: via})
	log.Printf("[%s] 监听 %s", via, ln.Addr())
	log.Fatal(g.Serve(ln))
}

func main() {
	pipe, err := winio.ListenPipe(`\\.\pipe\onedesk-e10`, &winio.PipeConfig{SecurityDescriptor: "D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;IU)"})
	if err != nil {
		log.Fatal(err)
	}
	sock := filepath.Join(os.TempDir(), "onedesk-e10.sock")
	os.Remove(sock)
	unix, err := stdnet.Listen("unix", sock)
	if err != nil {
		log.Fatal(err)
	}
	go serve("pipe", pipe)
	serve("unix", unix)
}
