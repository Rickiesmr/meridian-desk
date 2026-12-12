// 公网直连入口（node/direct.go，R-036）的单元测试：入口只开白名单里的方法，认人靠客户端证书，证书指纹对不上握不了手。
// 端到端（连接码、PIN、允许、总是允许）在 tests/acceptance/test_direct.py（T-R036-1、2）。
package node

import (
	"context"
	"encoding/pem"
	"net/netip"
	"path/filepath"
	"testing"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/codes"
	"google.golang.org/grpc/credentials"
	"google.golang.org/grpc/status"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/config"
	"meridiandesk/svc/direct"
	"meridiandesk/svc/guard"
	"meridiandesk/svc/pairing"
	"meridiandesk/svc/protocol/peerpb"
	"meridiandesk/svc/trust"
)

func directNode(t *testing.T) (*Node, pairing.Identity) {
	t.Helper()
	n, _ := listNode(t)
	host, err := pairing.LoadIdentity(pairing.FileStore(filepath.Join(t.TempDir(), "host.json")))
	if err != nil {
		t.Fatal(err)
	}
	guest, err := pairing.LoadIdentity(pairing.FileStore(filepath.Join(t.TempDir(), "guest.json")))
	if err != nil {
		t.Fatal(err)
	}
	n.o.Identity, n.o.Always = host, mustAlways(t)
	n.guard = guard.New(quietSystem{})
	n.controls = map[admission.RequestID]*control{}
	n.o.PublicIPv6 = func() (netip.Addr, bool) { return netip.IPv6Loopback(), true }
	n.o.SaveSettings = func(s config.Settings) error { return nil }
	n.dir.poke = make(chan struct{}, 1)
	n.settings.DirectOn = true
	n.reconcileDirect()
	t.Cleanup(func() { n.closeDirect("") })
	if n.dir.srv == nil {
		t.Fatalf("入口没开起来：%s", n.dir.problem)
	}
	return n, guest
}

// quietSystem 什么都不做的系统：入口开起来后要调防火墙，单元测试里不碰真防火墙。
type quietSystem struct{}

func (quietSystem) Console() guard.Console                { return guard.ConsoleDesktop }
func (quietSystem) FileVault() bool                       { return false }
func (quietSystem) OnPower() bool                         { return true }
func (quietSystem) KeepAwake(bool) error                  { return nil }
func (quietSystem) Edition() string                       { return guard.EditionWinPro }
func (quietSystem) Firewall(guard.Firewall) (bool, error) { return true, nil }
func (quietSystem) Changed() <-chan struct{}              { return make(chan struct{}) }

func mustAlways(t *testing.T) *trust.Always {
	a, err := trust.LoadAlways("")
	if err != nil {
		t.Fatal(err)
	}
	return a
}

func dialDirect(t *testing.T, n *Node, me pairing.Identity, fp [16]byte) peerpb.PeerClient {
	t.Helper()
	cfg, err := direct.ClientConfig(me.CertPEM, me.KeyPEM, fp)
	if err != nil {
		t.Fatal(err)
	}
	addr := netip.AddrPortFrom(netip.IPv6Loopback(), n.dir.port).String()
	conn, err := grpc.NewClient("passthrough:///"+addr, grpc.WithTransportCredentials(credentials.NewTLS(cfg)))
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { conn.Close() })
	return peerpb.NewPeerClient(conn)
}

func TestDirectEntryOnlyOpensControlMethods(t *testing.T) {
	n, guest := directNode(t)
	fp, _ := n.serverCodeFP()
	c := dialDirect(t, n, guest, fp)
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	if _, err := c.Hello(ctx, &peerpb.HelloRequest{}); err != nil {
		t.Fatalf("Hello 该放：%v", err)
	}
	if _, err := c.GetStatus(ctx, &peerpb.GetStatusRequest{}); status.Code(err) != codes.PermissionDenied {
		t.Fatalf("GetStatus 不该放：%v", err)
	}
	if _, err := c.RemoteRestart(ctx, &peerpb.RemoteRestartRequest{}); status.Code(err) != codes.PermissionDenied {
		t.Fatalf("远程重启不该放：%v", err)
	}
	if _, err := c.Rename(ctx, &peerpb.RenameRequest{}); status.Code(err) != codes.PermissionDenied {
		t.Fatalf("改名不该放：%v", err)
	}
	ws, err := c.WatchStatus(ctx, &peerpb.GetStatusRequest{})
	if err == nil {
		_, err = ws.Recv()
	}
	if status.Code(err) != codes.PermissionDenied {
		t.Fatalf("状态订阅不该放：%v", err)
	}
}

func TestDirectEntryRejectsWrongFingerprint(t *testing.T) {
	n, guest := directNode(t)
	fp, _ := n.serverCodeFP()
	fp[0] ^= 1
	c := dialDirect(t, n, guest, fp)
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Second)
	defer cancel()
	if _, err := c.Hello(ctx, &peerpb.HelloRequest{}); err == nil {
		t.Fatal("证书指纹对不上还握手成功了")
	}
}

func TestDirectCallerIsCertificate(t *testing.T) {
	n, guest := directNode(t)
	b, _ := pem.Decode([]byte(guest.CertPEM))
	want := direct.PersonID(b.Bytes)
	fp, _ := n.serverCodeFP()
	c := dialDirect(t, n, guest, fp)
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	// 打错 PIN 的请求：被拒绝的原因说明入口按 PIN 判了，人员编号由证书算出（总是允许名单里放上他就免 PIN）
	st, err := c.RequestControl(ctx, &peerpb.ControlRequest{RequestId: "r1", Pin: "000000x"})
	if err != nil {
		t.Fatal(err)
	}
	u, err := st.Recv()
	if err != nil || u.GetRefused().GetCode() != "DIRECT_PIN_WRONG" {
		t.Fatalf("错 PIN 该拒：%v %v", u, err)
	}
	if err := n.o.Always.Set(want, "dave", true, time.Now()); err != nil {
		t.Fatal(err)
	}
	st, err = c.RequestControl(ctx, &peerpb.ControlRequest{RequestId: "r2"})
	if err != nil {
		t.Fatal(err)
	}
	if u, err := st.Recv(); err != nil || u.GetRefused().GetCode() == "DIRECT_PIN_WRONG" {
		t.Fatalf("总是允许过的人不该再看 PIN：%v %v", u, err)
	}
}
