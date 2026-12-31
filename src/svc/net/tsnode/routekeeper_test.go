// 退出官方 Tailscale 后组网路由要自己补回来（bugfix.md 2026-12-31）。用假路由表，照 Mac 的规矩：同一网段只能有一条。
package tsnode

import (
	"errors"
	"net/netip"
	"testing"

	"tailscale.com/wgengine/router"
)

// macTable 是假的 Mac 路由表：网段 → 网卡。自己也当平台路由实现，照上游那样失败了不重试。
type macTable map[netip.Prefix]string

func (t macTable) Up() error    { return nil }
func (t macTable) Close() error { return nil }
func (t macTable) Set(c *router.Config) (err error) {
	for p, dev := range t {
		if dev == "ours" {
			delete(t, p)
		}
	}
	if c != nil {
		for _, p := range consolidate(c.Routes) {
			if e := t.add(p); e != nil {
				err = e
			}
		}
	}
	return err
}
func (t macTable) add(p netip.Prefix) error {
	if _, taken := t[p]; taken {
		return errors.New("File exists")
	}
	t[p] = "ours"
	return nil
}
func (t macTable) have() (map[netip.Prefix]bool, error) {
	m := map[netip.Prefix]bool{}
	for p := range t {
		m[p] = true
	}
	return m, nil
}
func (t macTable) quitOfficial() {
	for p, dev := range t {
		if dev == "official" {
			delete(t, p)
		}
	}
}

func TestRoutesComeBackAfterOfficialQuits(t *testing.T) {
	a, b := netip.MustParsePrefix("100.64.0.9/32"), netip.MustParsePrefix("100.64.0.20/32")
	cfg := &router.Config{Routes: []netip.Prefix{a, b}}
	for name, start := range map[string]func(macTable, *routeKeeper){
		"官方的先开着":  func(tb macTable, k *routeKeeper) { tb[a], tb[b] = "official", "official"; k.Set(cfg) },
		"官方的后来打开": func(tb macTable, k *routeKeeper) { k.Set(cfg); tb[a], tb[b] = "official", "official" },
	} {
		t.Run(name, func(t *testing.T) {
			tb := macTable{}
			k := &routeKeeper{Router: tb, logf: t.Logf, table: tb.have, add: tb.add}
			start(tb, k)
			k.check()
			if tb[a] != "official" || tb[b] != "official" {
				t.Fatalf("官方的还开着，不该和它抢：%v", tb)
			}
			tb.quitOfficial()
			k.check()
			if tb[a] != "ours" || tb[b] != "ours" {
				t.Fatalf("官方的退出后路由没补回来：%v", tb)
			}
		})
	}
}

// 相邻地址会合并成一条，不能当成丢了又逐条加；退出登录（路由清空）后也不能把旧的加回去。
func TestRoutesNotReaddedNeedlessly(t *testing.T) {
	tb, added := macTable{}, 0
	k := &routeKeeper{Router: tb, logf: t.Logf, table: tb.have, add: func(p netip.Prefix) error { added++; return tb.add(p) }}
	k.Set(&router.Config{Routes: []netip.Prefix{netip.MustParsePrefix("100.64.0.2/32"), netip.MustParsePrefix("100.64.0.3/32")}})
	k.check()
	k.Set(nil)
	k.check()
	if added != 0 || len(tb) != 0 {
		t.Fatalf("不该补路由：补了 %d 条，表 %v", added, tb)
	}
}
