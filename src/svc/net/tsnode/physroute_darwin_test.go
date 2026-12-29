// specs/005 T-R506-4：在真的 Mac 上、真的开着全隧道 VPN 时，组网的套接字选完网卡后 IPv6 通了。没开 VPN 就跳过。
// 只发几个 STUN 请求，不改系统设置，不需要 root。
package tsnode

import (
	"context"
	"net"
	"testing"
	"time"

	"tailscale.com/net/netmon"
	"tailscale.com/net/netns"
	"tailscale.com/net/stun"
	"tailscale.com/util/eventbus"
)

func TestRealVPNBypass(t *testing.T) {
	def, tunnel, phys := readRoutes()
	t.Logf("默认网卡 %q，是 VPN：%v，物理网卡 %+v", def, tunnel, phys)
	if !tunnel || len(phys) == 0 {
		t.Skip("这台 Mac 现在没开全隧道 VPN")
	}
	bus := eventbus.New()
	defer bus.Close()
	mon, err := netmon.New(bus, t.Logf)
	if err != nil {
		t.Fatal(err)
	}
	defer mon.Close()
	mon.Start() // 真服务里由引擎启动
	ask := func(network string) (replies int) {
		pc, err := netns.Listener(t.Logf, mon).ListenPacket(context.Background(), network, ":0")
		if err != nil {
			t.Fatal(err)
		}
		defer pc.Close()
		for _, h := range []string{"derp1f.tailscale.com:3478", "derp20b.tailscale.com:3478", "stun.cloudflare.com:3478"} {
			if a, err := net.ResolveUDPAddr(network, h); err == nil {
				pc.WriteTo(stun.Request(stun.NewTxID()), a)
			}
		}
		pc.SetReadDeadline(time.Now().Add(2 * time.Second))
		b := make([]byte, 1500)
		for {
			if _, _, err := pc.ReadFrom(b); err != nil {
				return replies
			}
			replies++
		}
	}
	t.Logf("选网卡之前：IPv4 回了 %d 个，IPv6 回了 %d 个", ask("udp4"), ask("udp6"))
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	followPhysical(ctx, mon, t.Logf)
	time.Sleep(1500 * time.Millisecond) // 等 netmon 换上新的默认网卡
	v4, v6 := ask("udp4"), ask("udp6")
	t.Logf("选网卡之后：IPv4 回了 %d 个，IPv6 回了 %d 个", v4, v6)
	for _, p := range phys {
		if p.name != mon.InterfaceState().DefaultRouteInterface {
			continue
		}
		if (p.v4 && v4 == 0) || (p.v6 && v6 == 0) {
			t.Fatal("选了物理网卡，还是不通")
		}
		return
	}
	t.Fatalf("没换到物理网卡，现在是 %q", mon.InterfaceState().DefaultRouteInterface)
}
