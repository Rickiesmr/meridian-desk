// Mac 上读路由表、加路由（routekeeper.go）。
package tsnode

import (
	"context"
	"fmt"
	"net"
	"net/netip"
	"os/exec"
	"strings"
	"syscall"

	"golang.org/x/net/route"
	"golang.org/x/sys/unix"
	"tailscale.com/types/logger"
	"tailscale.com/wgengine/router"
)

// keepRoutes 包住 r 并开始盯路由；dev 是我们的组网网卡名。
func keepRoutes(ctx context.Context, r router.Router, dev string, logf logger.Logf) router.Router {
	k := &routeKeeper{Router: r, logf: logf, table: routeTable, add: func(p netip.Prefix) error { return addRoute(p, dev) }}
	go k.run(ctx)
	return k
}

// addRoute 用和上游 router_userspace_bsd.go 一样的命令，删的时候才对得上。
func addRoute(p netip.Prefix, dev string) error {
	family := "-inet"
	if p.Addr().Is6() {
		family = "-inet6"
	}
	out, err := exec.Command("/sbin/route", "-q", "-n", "add", family, p.Masked().String(), "-iface", dev).CombinedOutput()
	if err != nil {
		return fmt.Errorf("%w：%s", err, strings.TrimSpace(string(out)))
	}
	return nil
}

// routeTable 列出现有的网段。系统为正在用的连接临时克隆的、只限某块网卡的不算：它们不是谁设的路由，
// 官方客户端退出后可能还留一会儿，算进去就会以为路由还在。
func routeTable() (map[netip.Prefix]bool, error) {
	rib, err := route.FetchRIB(syscall.AF_UNSPEC, syscall.NET_RT_DUMP2, 0)
	if err != nil {
		return nil, fmt.Errorf("读路由表：%w", err)
	}
	msgs, err := route.ParseRIB(syscall.NET_RT_IFLIST2, rib)
	if err != nil {
		return nil, fmt.Errorf("读路由表：%w", err)
	}
	have := map[netip.Prefix]bool{}
	for _, m := range msgs {
		rm, ok := m.(*route.RouteMessage)
		if !ok || rm.Flags&unix.RTF_UP == 0 || rm.Flags&(unix.RTF_WASCLONED|unix.RTF_IFSCOPE|unix.RTF_HOST) != 0 {
			continue
		}
		if p, ok := routePrefix(rm); ok {
			have[p] = true
		}
	}
	return have, nil
}

// routePrefix 取这条路由的网段。
func routePrefix(rm *route.RouteMessage) (netip.Prefix, bool) {
	if len(rm.Addrs) <= unix.RTAX_NETMASK {
		return netip.Prefix{}, false
	}
	switch d := rm.Addrs[unix.RTAX_DST].(type) {
	case *route.Inet4Addr:
		if m, ok := rm.Addrs[unix.RTAX_NETMASK].(*route.Inet4Addr); ok {
			ones, _ := net.IPMask(m.IP[:]).Size()
			return netip.PrefixFrom(netip.AddrFrom4(d.IP), ones), true
		}
	case *route.Inet6Addr:
		if m, ok := rm.Addrs[unix.RTAX_NETMASK].(*route.Inet6Addr); ok {
			ones, _ := net.IPMask(m.IP[:]).Size()
			return netip.PrefixFrom(netip.AddrFrom16(d.IP), ones), true
		}
	}
	return netip.Prefix{}, false
}
