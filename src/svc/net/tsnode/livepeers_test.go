// 对方换地址后还能直连的测试（2026-12-30 公司电脑一直中继，bugfix.md；specs/005 R-503、R-008）。
package tsnode

import (
	"net/netip"
	"slices"
	"testing"

	"tailscale.com/ipn"
	"tailscale.com/ipn/ipnstate"
	"tailscale.com/tailcfg"
	"tailscale.com/types/key"
	"tailscale.com/types/netmap"
)

// staleMaps 照 Tailscale 的真实行为：对方换地址只来增量，NetMap() 还是旧地址，NetMapWithPeers() 才是新的。
type staleMaps struct{ old, live *netmap.NetworkMap }

func (s staleMaps) NetMap() *netmap.NetworkMap          { return s.old }
func (s staleMaps) NetMapWithPeers() *netmap.NetworkMap { return s.live }

func mapWith(ep string) *netmap.NetworkMap {
	return &netmap.NetworkMap{Peers: []tailcfg.NodeView{
		(&tailcfg.Node{ID: 1, StableID: "desk", Endpoints: []netip.AddrPort{netip.MustParseAddrPort(ep)}}).View()}}
}

// 对方换了 IPv6 地址：绕过 VPN 的路由要跟到新地址。
func TestBypassFollowsNewPeerAddr(t *testing.T) {
	m := staleMaps{old: mapWith("[2001:db8:1::1]:41641"), live: mapWith("[2001:db8:1::2]:41641")}
	got := bypassTargets(liveNetMap(m))
	if want := netip.MustParseAddr("2001:db8:1::2"); !slices.Contains(got, want) {
		t.Fatalf("要绕行的地址是 %v，没有对方的新地址 %v", got, want)
	}
}

// 引擎状态里对方的 Addrs 永远是空的；对方有没有公网 IPv6 要从网络图里看出来，否则长时间中继不会换端口。
func TestStatePeerPublicV6(t *testing.T) {
	for ep, want := range map[string]bool{"[2001:db8:1::2]:41641": true, "192.168.8.155:41641": false} {
		s := &ipnstate.Status{BackendState: ipn.Running.String(), Self: &ipnstate.PeerStatus{ID: "self"},
			Peer: map[key.NodePublic]*ipnstate.PeerStatus{key.NewNode().Public(): {ID: "desk", Online: true}}}
		st := stateFrom(s, mapWith(ep))
		if len(st.Peers) != 1 || st.Peers[0].PublicV6 != want {
			t.Errorf("对方公布 %s：Peers=%+v，PublicV6 要 %v", ep, st.Peers, want)
		}
	}
}
