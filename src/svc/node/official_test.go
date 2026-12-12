// D-11：官方客户端开着 / 关掉时，账号状态里的 official_client_running 跟着变并推给订阅方。
package node

import (
	"context"
	"sync/atomic"
	"testing"
	"time"

	onet "meridiandesk/svc/net"
)

func TestWatchOfficialPushesChange(t *testing.T) {
	n := &Node{o: Options{Net: &stubNet{st: onet.State{}}}} // list_test.go 的假组网：没登录
	_, sub := n.acctSubs.add()                              // 有订阅方时推送走一遍真实路径
	go func() {
		for range sub {
		}
	}()
	var running atomic.Bool
	running.Store(true)
	n.o.OfficialClient = running.Load
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	go n.watchOfficial(ctx)
	wait := func(want bool) {
		t.Helper()
		for end := time.Now().Add(5 * time.Second); time.Now().Before(end); time.Sleep(20 * time.Millisecond) {
			if (&ipcServer{n: n}).account().OfficialClientRunning == want {
				return
			}
		}
		t.Fatalf("official_client_running 没变成 %v", want)
	}
	wait(true)
	running.Store(false)
	wait(false)
}
