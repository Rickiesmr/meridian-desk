// specs/005 的测试计划 T-R501-1、T-R501-2、T-R502-1、T-R503-1、T-R503-2、T-R504-1、T-R504-2。
// 地址是编的：公网样子的 IPv4、IPv6，加上各类不该绕行的地址。
package vpnbypass

import (
	"errors"
	"net/netip"
	"path/filepath"
	"testing"
)

type fakeTable struct {
	v4, v6  *Gateway
	routes  map[Route]bool // 系统里现有的路由（含别人的）
	gwErr   error
	adds    int
	deletes int
}

func (f *fakeTable) Gateways() (*Gateway, *Gateway, error) { return f.v4, f.v6, f.gwErr }
func (f *fakeTable) Add(r Route) error {
	if f.routes[r] {
		return ErrExists
	}
	f.routes[r] = true
	f.adds++
	return nil
}
func (f *fakeTable) Delete(r Route) error {
	delete(f.routes, r)
	f.deletes++
	return nil
}

func newFake() *fakeTable { return &fakeTable{routes: map[Route]bool{}} }

var (
	gw4  = &Gateway{If: 9, NextHop: netip.MustParseAddr("192.168.5.1")}
	gw6  = &Gateway{If: 9, NextHop: netip.MustParseAddr("fe80::5")}
	pub4 = netip.MustParseAddr("8.8.4.4")
	pub6 = netip.MustParseAddr("2400:cb00:1:2::10")
	new6 = netip.MustParseAddr("2400:cb00:9:9::10")
)

func addrs(ss ...string) []netip.Addr {
	var out []netip.Addr
	for _, s := range ss {
		out = append(out, netip.MustParseAddr(s))
	}
	return out
}

// T-R501-1：没开全隧道 VPN 时一条不加，之前自己加过的全删。
func TestNoGatewayClearsOwned(t *testing.T) {
	f := newFake()
	old := Route{Dst: netip.PrefixFrom(pub6, 128), If: 9, NextHop: gw6.NextHop}
	f.routes[old] = true
	s := &Syncer{T: f, Owned: map[Route]bool{old: true}}
	res, err := s.Sync([]netip.Addr{pub4, pub6})
	if err != nil || res.Added != 0 || res.Removed != 1 || len(f.routes) != 0 || res.HasV4 || res.HasV6 {
		t.Fatalf("res=%+v err=%v routes=%v", res, err, f.routes)
	}
}

// T-R501-2：只有 IPv6 被忽略默认路由时，只给 IPv6 地址加。
func TestOnlyV6Gateway(t *testing.T) {
	f := newFake()
	f.v6 = gw6
	s := &Syncer{T: f}
	res, err := s.Sync([]netip.Addr{pub4, pub6})
	if err != nil || res.Added != 1 || !f.routes[Route{Dst: netip.PrefixFrom(pub6, 128), If: 9, NextHop: gw6.NextHop}] {
		t.Fatalf("res=%+v err=%v routes=%v", res, err, f.routes)
	}
}

// T-R502-1：私网、组网自身地址、链路本地、回环、组播、IPv4 映射的私网都不加；IPv4 映射的公网按 IPv4 加。
func TestOnlyPublicUnicast(t *testing.T) {
	bad := addrs("192.168.8.155", "10.0.0.1", "100.110.63.73", "fd7a:115c:a1e0::1", "fd2d:94e5:7429::1",
		"fe80::1", "127.0.0.1", "::1", "ff02::1", "::ffff:192.168.1.1", "0.0.0.0", "::")
	for _, a := range bad {
		if Eligible(a) {
			t.Errorf("%v 不该绕行", a)
		}
	}
	got := Want(append(bad, netip.MustParseAddr("::ffff:8.8.4.4"), pub6), gw4, gw6)
	if len(got) != 2 || got[0].Dst != netip.PrefixFrom(pub4, 32) || got[1].Dst != netip.PrefixFrom(pub6, 128) {
		t.Fatalf("got %v", got)
	}
}

// T-R503-1：对方 IPv6 前缀变了，新地址加上、旧地址删掉，而且先加后删。
func TestPrefixChange(t *testing.T) {
	f := newFake()
	f.v6 = gw6
	s := &Syncer{T: f}
	if _, err := s.Sync([]netip.Addr{pub6}); err != nil {
		t.Fatal(err)
	}
	res, err := s.Sync([]netip.Addr{new6})
	if err != nil || res.Added != 1 || res.Removed != 1 || res.Owned != 1 {
		t.Fatalf("res=%+v err=%v", res, err)
	}
	if !f.routes[Route{Dst: netip.PrefixFrom(new6, 128), If: 9, NextHop: gw6.NextHop}] || len(f.routes) != 1 {
		t.Fatalf("routes=%v", f.routes)
	}
}

// T-R503-2：物理网关变了（换了网线口、路由器换了地址），按新网关重加。
func TestGatewayChange(t *testing.T) {
	f := newFake()
	f.v6 = gw6
	s := &Syncer{T: f}
	s.Sync([]netip.Addr{pub6})
	f.v6 = &Gateway{If: 12, NextHop: netip.MustParseAddr("fe80::1")}
	res, err := s.Sync([]netip.Addr{pub6})
	if err != nil || res.Added != 1 || res.Removed != 1 {
		t.Fatalf("res=%+v err=%v", res, err)
	}
	if !f.routes[Route{Dst: netip.PrefixFrom(pub6, 128), If: 12, NextHop: netip.MustParseAddr("fe80::1")}] || len(f.routes) != 1 {
		t.Fatalf("routes=%v", f.routes)
	}
}

// T-R504-1：系统里已有同一条路由（别人加的）：不重复加、不记为自己的，之后不需要了也不删。
func TestForeignRouteUntouched(t *testing.T) {
	f := newFake()
	f.v6 = gw6
	foreign := Route{Dst: netip.PrefixFrom(pub6, 128), If: 9, NextHop: gw6.NextHop}
	f.routes[foreign] = true
	s := &Syncer{T: f}
	res, err := s.Sync([]netip.Addr{pub6})
	if err != nil || res.Added != 0 || res.Owned != 0 {
		t.Fatalf("res=%+v err=%v", res, err)
	}
	s.Sync(nil)
	if !f.routes[foreign] || f.deletes != 0 {
		t.Fatalf("别人的路由被删了：%v deletes=%d", f.routes, f.deletes)
	}
}

// T-R504-2：上次异常退出留下记录：读回来、清掉，再按现在要的重加（重启过电脑时旧路由已不在，不能当它还在）。
func TestStateRoundTripAndRestart(t *testing.T) {
	path := filepath.Join(t.TempDir(), StateFile)
	f := newFake()
	f.v4, f.v6 = gw4, gw6
	s := &Syncer{T: f, Save: SaveTo(path)}
	if _, err := s.Sync([]netip.Addr{pub4, pub6}); err != nil {
		t.Fatal(err)
	}
	loaded := LoadOwned(path)
	if len(loaded) != 2 {
		t.Fatalf("记录读回 %d 条", len(loaded))
	}
	// 模拟重启电脑：系统路由没了，记录还在
	f2 := newFake()
	f2.v4, f2.v6 = gw4, gw6
	s2 := &Syncer{T: f2, Owned: loaded, Save: SaveTo(path)}
	if _, err := s2.Clear(); err != nil {
		t.Fatal(err)
	}
	res, err := s2.Sync([]netip.Addr{pub4, pub6})
	if err != nil || res.Added != 2 || len(f2.routes) != 2 {
		t.Fatalf("res=%+v err=%v routes=%v", res, err, f2.routes)
	}
	if len(LoadOwned(filepath.Join(t.TempDir(), "没有这个文件.json"))) != 0 {
		t.Fatal("文件不在应返回空")
	}
}

// 读网关失败时什么都不动，不误删。
func TestGatewayErrorKeepsRoutes(t *testing.T) {
	f := newFake()
	f.v6 = gw6
	s := &Syncer{T: f}
	s.Sync([]netip.Addr{pub6})
	f.gwErr = errors.New("读不到")
	if _, err := s.Sync(nil); err == nil || len(f.routes) != 1 {
		t.Fatalf("err=%v routes=%v", err, f.routes)
	}
}
