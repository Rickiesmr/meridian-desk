// 和官方 Tailscale 同时开着、官方的退出后，组网路由都要对（bugfix.md 2026-12-31）。
// 用假路由表，照 Mac 的规矩：普通路由同一网段只能有一条，限本网卡的另外存。
package tsnode

import (
	"errors"
	"net/netip"
	"testing"

	"tailscale.com/wgengine/router"
)

// macTable 是假的 Mac 路由表。自己也当平台路由实现，照上游那样失败了不重试。
type macTable struct {
	dev    map[netip.Prefix]string // 普通路由：网段 → 网卡
	scoped bool                    // 限我们网卡的 100.64.0.0/10
	adds   int
}

func (t *macTable) Up() error    { return nil }
func (t *macTable) Close() error { return nil }
func (t *macTable) Set(c *router.Config) (err error) {
	t.quit("ours")
	if c != nil {
		for _, p := range consolidate(c.Routes) {
			err = errors.Join(err, t.plain(p))
		}
	}
	return err
}
func (t *macTable) plain(p netip.Prefix) error {
	if _, taken := t.dev[p]; taken {
		return errors.New("File exists")
	}
	t.dev[p] = "ours"
	return nil
}
func (t *macTable) add(p netip.Prefix, scoped bool) error {
	t.adds++
	if !scoped {
		return t.plain(p)
	}
	t.scoped = p == cgnat
	return nil
}
func (t *macTable) have() (routes, error) {
	r := routes{all: map[netip.Prefix]bool{}, scoped: t.scoped}
	for p := range t.dev {
		r.all[p] = true
	}
	return r, nil
}
func (t *macTable) quit(who string) {
	for p, dev := range t.dev {
		if dev == who {
			delete(t.dev, p)
		}
	}
}

func newKeeper(t *testing.T) (*macTable, *routeKeeper) {
	tb := &macTable{dev: map[netip.Prefix]string{}}
	return tb, &routeKeeper{Router: tb, logf: t.Logf, table: tb.have, add: tb.add}
}

func TestRoutesWithOfficialClient(t *testing.T) {
	a, b := netip.MustParsePrefix("100.64.0.9/32"), netip.MustParsePrefix("100.64.0.20/32")
	cfg := &router.Config{Routes: []netip.Prefix{a, b}}
	official := func(tb *macTable) { tb.dev[a], tb.dev[b] = "official", "official" }
	for name, start := range map[string]func(*macTable, *routeKeeper){
		"官方的先开着":  func(tb *macTable, k *routeKeeper) { official(tb); k.Set(cfg) },
		"官方的后来打开": func(tb *macTable, k *routeKeeper) { k.Set(cfg); official(tb) },
	} {
		t.Run(name, func(t *testing.T) {
			tb, k := newKeeper(t)
			start(tb, k)
			k.check()
			if !tb.scoped {
				t.Fatal("没加限本网卡的路由，官方的开着时别的电脑连不进来")
			}
			if tb.dev[a] != "official" || tb.dev[b] != "official" {
				t.Fatalf("官方的还开着，不该抢它的路由：%v", tb.dev)
			}
			tb.quit("official")
			k.check()
			if tb.dev[a] != "ours" || tb.dev[b] != "ours" {
				t.Fatalf("官方的退出后路由没补回来：%v", tb.dev)
			}
		})
	}
}

// 相邻地址会合并成一条，不能当成丢了又逐条加；路由都在时不再动；退出登录（路由清空）后不能把旧的加回去。
func TestRoutesNotReaddedNeedlessly(t *testing.T) {
	tb, k := newKeeper(t)
	k.Set(&router.Config{Routes: []netip.Prefix{netip.MustParsePrefix("100.64.0.2/32"), netip.MustParsePrefix("100.64.0.3/32")}})
	k.check()
	k.check()
	k.Set(nil)
	k.check()
	if tb.adds != 1 || len(tb.dev) != 0 {
		t.Fatalf("只该加一次限本网卡的路由：加了 %d 条，表 %v", tb.adds, tb.dev)
	}
}
