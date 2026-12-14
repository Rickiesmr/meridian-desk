// 设备列表的拼法（K-02：R-004 合并多节点和离线缓存、R-008 连接方式、R-017 版本过旧）。
// 端到端的在 tests/acceptance/test_network.py；这里覆盖验收测试不好造的情况（旧节点、两个都离线、检测结果过期）。
package node

import (
	"context"
	"errors"
	"io"
	"log/slog"
	stdnet "net"
	"testing"
	"time"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/clock"
	"meridiandesk/svc/guard"
	onet "meridiandesk/svc/net"
	"meridiandesk/svc/peercache"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
)

// stubNet 是只给出组网状态的假组网。
type stubNet struct{ st onet.State }

func (s *stubNet) State() onet.State                   { return s.st }
func (s *stubNet) Changed() <-chan struct{}            { return make(chan struct{}) }
func (s *stubNet) WhoIs(string) (onet.Who, error)      { return onet.Who{}, errors.New("不认识") }
func (s *stubNet) Listen(int) (stdnet.Listener, error) { return nil, errors.New("不监听") }
func (s *stubNet) Dial(context.Context, string, int) (stdnet.Conn, error) {
	return nil, errors.New("不拨号")
}
func (s *stubNet) Login(context.Context) (string, error) { return "", nil }
func (s *stubNet) Logout(context.Context) error           { return nil }
func (s *stubNet) SetName(_ context.Context, name string) error {
	s.st.Self.Name = name
	return nil
}
func (s *stubNet) Repunch() (uint16, error) { return 50000, nil }
func (s *stubNet) Ping(context.Context, string) (onet.PingResult, error) {
	return onet.PingResult{Direct: true, Latency: 8 * time.Millisecond}, nil
}

var listT0 = time.Date(2026, 12, 9, 8, 0, 0, 0, time.UTC)

func listNode(t *testing.T, peers ...onet.Node) (*Node, *clock.Fake) {
	t.Helper()
	cache, _ := peercache.Load("")
	clk := clock.NewFake(listT0)
	n := &Node{o: Options{Net: &stubNet{st: onet.State{LoggedIn: true,
		Self: onet.Node{ID: "self", Name: "书房电脑", UserID: "alice", Online: true}, Peers: peers}},
		Clock: clk, Log: slog.New(slog.NewTextHandler(io.Discard, nil)), Peers: cache, InstallID: "i-self", OS: "win",
		Protocol: Version{1, 0}, VersionTable: DefaultVersionTable},
		adm: admission.New(admission.Options{}), guard: guard.New(nil), peers: map[string]*peerInfo{}, pings: map[string]pingResult{}}
	return n, clk
}

func (n *Node) addLive(nd onet.Node, install string) *peerInfo {
	p := &peerInfo{node: nd, hello: &peerpb.HelloReply{InstallId: install, Os: "mac"}, cancel: func() {},
		status: &peerpb.Status{AllowControl: true, PermissionsOk: true}}
	n.peers[nd.ID] = p
	return p
}

func names(l *ipcpb.DeviceList) []string {
	var out []string
	for _, d := range l.Devices {
		out = append(out, d.Name)
	}
	return out
}

func TestOfflineRowFromCacheOnlyWhileNodeStillVisible(t *testing.T) {
	mac := onet.Node{ID: "n-mac", Name: "办公室电脑", UserID: "alice"}
	n, _ := listNode(t, mac)
	_ = n.o.Peers.Put(peercache.Entry{NodeID: "n-mac", InstallID: "i-mac", Name: "办公室电脑", OS: "mac", FileVault: true, LastSeen: listT0})
	_ = n.o.Peers.Put(peercache.Entry{NodeID: "n-gone", InstallID: "i-gone", Name: "收回分享的电脑", LastSeen: listT0})
	l := n.deviceList()
	if len(l.Devices) != 2 {
		t.Fatalf("要本机加一台离线的，得到 %v", names(l))
	}
	d := l.Devices[1]
	if d.Online || d.Label != "offline" || d.CanConnect || !d.Filevault || d.LastSeen != "2026-12-09T08:00:00Z" {
		t.Fatalf("离线行不对：%+v", d)
	}
}

func TestNodesOfOneInstallMergeOnlinePreferred(t *testing.T) {
	old := onet.Node{ID: "n-old", Name: "办公室电脑", UserID: "alice"}
	cur := onet.Node{ID: "n-new", Name: "办公室电脑", UserID: "alice", Online: true, Direct: true}
	n, _ := listNode(t, old, cur)
	_ = n.o.Peers.Put(peercache.Entry{NodeID: "n-old", InstallID: "i-mac", Name: "办公室电脑", LastSeen: listT0})
	n.addLive(cur, "i-mac")
	l := n.deviceList()
	if got := names(l); len(got) != 2 || !l.Devices[1].Online {
		t.Fatalf("同一个安装编号要合成一行且取在线的：%v %+v", got, l.Devices)
	}
}

func TestTwoOfflineNodesKeepLatest(t *testing.T) {
	a := onet.Node{ID: "a", UserID: "alice"}
	b := onet.Node{ID: "b", UserID: "alice"}
	n, _ := listNode(t, a, b)
	_ = n.o.Peers.Put(peercache.Entry{NodeID: "a", InstallID: "i-mac", Name: "旧名字", LastSeen: listT0})
	_ = n.o.Peers.Put(peercache.Entry{NodeID: "b", InstallID: "i-mac", Name: "新名字", LastSeen: listT0.Add(time.Hour)})
	if got := names(n.deviceList()); len(got) != 2 || got[1] != "新名字" {
		t.Fatalf("两个都离线时留上次在线晚的：%v", got)
	}
}

func TestOwnOldNodeFoldsIntoSelfRow(t *testing.T) {
	mine := onet.Node{ID: "n-self-old", Name: "书房电脑", UserID: "alice"}
	n, _ := listNode(t, mine)
	_ = n.o.Peers.Put(peercache.Entry{NodeID: "n-self-old", InstallID: "i-self", Name: "书房电脑", LastSeen: listT0})
	if got := names(n.deviceList()); len(got) != 1 {
		t.Fatalf("本机重新登录前的旧节点不该再出一行：%v", got)
	}
}

func TestSharedOutNodeHidden(t *testing.T) {
	bob := onet.Node{ID: "n-bob", Name: "bob 的电脑", UserID: "bob", Online: true} // 我分享给 bob 后能看到他的节点
	n, _ := listNode(t, bob)
	n.addLive(bob, "i-bob")
	if got := names(n.deviceList()); len(got) != 1 {
		t.Fatalf("不是我的、也不是分享给我的不显示：%v", got)
	}
}

func TestVersionTooOldRow(t *testing.T) {
	old := onet.Node{ID: "n-old", Name: "旧电脑", UserID: "alice", Online: true}
	n, _ := listNode(t, old)
	p := n.addLive(old, "i-old")
	p.minApp = "2.0"
	d := n.deviceList().Devices[1]
	if d.Label != "version_too_old" || d.MinAppVersion != "2.0" || d.UpgradeSelf || d.CanConnect {
		t.Fatalf("版本过旧行不对：%+v", d)
	}
}

func TestRecheckOverridesUntilStale(t *testing.T) {
	mac := onet.Node{ID: "n-mac", Name: "办公室电脑", UserID: "alice", Online: true, Relay: "tok"} // 组网状态还说中继
	n, clk := listNode(t, mac)
	n.addLive(mac, "i-mac")
	if k := n.deviceList().Devices[1].Link.Kind; k != "relay" {
		t.Fatalf("没检测前按组网状态：%s", k)
	}
	if code := n.recheck(context.Background(), "i-mac"); code != "" {
		t.Fatalf("重新检测失败：%s", code)
	}
	l := n.deviceList().Devices[1].Link
	if l.Kind != "direct" || l.LatencyMs != 8 {
		t.Fatalf("检测后要用检测结果：%+v", l)
	}
	clk.Set(listT0.Add(pingFresh))
	if k := n.deviceList().Devices[1].Link.Kind; k != "relay" {
		t.Fatalf("检测结果过期后回到组网状态：%s", k)
	}
	if code := n.recheck(context.Background(), "没有这台"); code != "UNAVAILABLE" {
		t.Fatalf("没有在线节点的设备：%s", code)
	}
}
