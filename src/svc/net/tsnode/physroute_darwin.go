// Mac 上读路由表、试物理网卡通不通，把选中的网卡告诉 Tailscale（physroute.go，specs/005 R-506）。
package tsnode

import (
	"context"
	"net"
	"slices"
	"syscall"
	"time"

	"golang.org/x/net/route"
	"golang.org/x/sys/unix"
	"tailscale.com/net/dnsfallback"
	"tailscale.com/net/netmon"
	"tailscale.com/net/netns"
	"tailscale.com/types/logger"
)

const (
	physEvery     = 15 * time.Second // 网卡没变、只有路由变了时系统不通知，靠它跟上
	physDialAfter = 3 * time.Second
	physDialMax   = 8 // 试几个中继：分散在不同地区，任何一个通就算通
)

// followPhysical 先选一次再返回（赶在建引擎的套接字之前），之后在后台跟着网络变化，直到 ctx 结束。
func followPhysical(ctx context.Context, mon *netmon.Monitor, logf logger.Logf) {
	p := &physPicker{reach: func(i physIface) bool { return reachRelay(ctx, i) }}
	last, lastTunnel := "", false
	step := func() {
		def, tunnel, phys := readRoutes()
		name := p.pick(def, tunnel, phys, time.Now())
		if tunnel != lastTunnel || name != last {
			logf("绕过本机 VPN：默认网卡 %q 是不是 VPN=%v，组网走 %q（空是由系统定）", def, tunnel, name)
			lastTunnel = tunnel
		}
		if name != last {
			last = name
			netmon.UpdateLastKnownDefaultRouteInterface(name)
			mon.Poll() // 默认网卡换了，Tailscale 会重绑套接字、重新找直连
		}
	}
	step()
	kick := make(chan struct{}, 1)
	unregister := mon.RegisterChangeCallback(func(*netmon.ChangeDelta) {
		select {
		case kick <- struct{}{}:
		default:
		}
	})
	go func() {
		defer unregister()
		t := time.NewTicker(physEvery)
		defer t.Stop()
		for {
			select {
			case <-ctx.Done():
				return
			case <-t.C:
			case <-kick:
			}
			step()
		}
	}()
}

// readRoutes 从系统路由表读：默认路由在哪块网卡、它是不是隧道、哪些物理网卡有自己的网关。
//
// VPN 接管后，物理网卡的默认路由还在，只是变成“限本网卡”（netstat 里的 I 标志），绑了那块网卡的套接字照样用它。
// VPN 的 IPv4 默认路由可能不带网关（link#31），所以默认路由不看有没有网关；两个地址族只要有一个被隧道接管就算。
func readRoutes() (def string, tunnel bool, phys []physIface) {
	rib, err := route.FetchRIB(syscall.AF_UNSPEC, syscall.NET_RT_DUMP2, 0)
	if err != nil {
		return "", false, nil
	}
	msgs, err := route.ParseRIB(syscall.NET_RT_IFLIST2, rib)
	if err != nil {
		return "", false, nil
	}
	for _, m := range msgs {
		rm, ok := m.(*route.RouteMessage)
		if !ok || rm.Flags&unix.RTF_UP == 0 {
			continue
		}
		v4, v6 := isDefault(rm)
		if !v4 && !v6 {
			continue
		}
		ifc, err := net.InterfaceByIndex(rm.Index)
		if err != nil || ifc.Flags&net.FlagUp == 0 {
			continue
		}
		p2p := ifc.Flags&net.FlagPointToPoint != 0
		if rm.Flags&unix.RTF_IFSCOPE == 0 {
			if def == "" || (p2p && !tunnel) {
				def, tunnel = ifc.Name, p2p
			}
		}
		if p2p || rm.Flags&unix.RTF_GATEWAY == 0 {
			continue
		}
		i := slices.IndexFunc(phys, func(c physIface) bool { return c.index == ifc.Index })
		if i < 0 {
			i = len(phys)
			phys = append(phys, physIface{name: ifc.Name, index: ifc.Index})
		}
		phys[i].v4 = phys[i].v4 || v4
		phys[i].v6 = phys[i].v6 || v6
	}
	return def, tunnel, phys
}

// isDefault 判断是不是默认路由（0.0.0.0/0、::/0），是哪个地址族的。
func isDefault(rm *route.RouteMessage) (v4, v6 bool) {
	if len(rm.Addrs) <= unix.RTAX_NETMASK {
		return false, false
	}
	switch d := rm.Addrs[unix.RTAX_DST].(type) {
	case *route.Inet4Addr:
		m, ok := rm.Addrs[unix.RTAX_NETMASK].(*route.Inet4Addr)
		return ok && d.IP == [4]byte{} && m.IP == [4]byte{}, false
	case *route.Inet6Addr:
		m, ok := rm.Addrs[unix.RTAX_NETMASK].(*route.Inet6Addr)
		return false, ok && d.IP == [16]byte{} && m.IP == [16]byte{}
	}
	return false, false
}

// reachRelay 从这块网卡直接连几个中继服务器的 443 端口，有一个连上就算通。地址用 Tailscale 自带的那份，
// 不查 DNS：VPN 开着时 DNS 也归 VPN 管，而且没登录时还没有网络图。
func reachRelay(ctx context.Context, i physIface) bool {
	ctx, cancel := context.WithTimeout(ctx, physDialAfter)
	defer cancel()
	dm := dnsfallback.GetDERPMap()
	ok := make(chan bool, physDialMax)
	n := 0
	for _, id := range dm.RegionIDs() {
		r := dm.Regions[id]
		if n == physDialMax {
			break
		}
		if len(r.Nodes) == 0 {
			continue
		}
		network, host := "tcp4", r.Nodes[0].IPv4
		if !i.v4 {
			network, host = "tcp6", r.Nodes[0].IPv6
		}
		if net.ParseIP(host) == nil {
			continue
		}
		n++
		go func() {
			var lc net.ListenConfig
			if netns.SetListenConfigInterfaceIndex(&lc, i.index) != nil {
				ok <- false
				return
			}
			d := net.Dialer{Control: lc.Control}
			c, err := d.DialContext(ctx, network, net.JoinHostPort(host, "443"))
			if err == nil {
				c.Close()
			}
			ok <- err == nil
		}()
	}
	for range n {
		if <-ok {
			return true
		}
	}
	return false
}
