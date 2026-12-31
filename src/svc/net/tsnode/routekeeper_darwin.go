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
	k := &routeKeeper{Router: r, logf: logf, table: func() (routes, error) { return routeTable(dev) },
		add: func(p netip.Prefix, scoped bool) error { return addRoute(p, dev, scoped) }}
	go k.run(ctx)
	return k
}

// addRoute 加一条路由。普通的用和上游 router_userspace_bsd.go 一样的命令，删的时候才对得上；
// 限本网卡的上游不知道，不用删：服务退出时网卡没了，系统一起清掉。
func addRoute(p netip.Prefix, dev string, scoped bool) error {
	family := "-inet"
	if p.Addr().Is6() {
		family = "-inet6"
	}
	args := []string{"-q", "-n", "add", family, p.Masked().String(), "-iface", dev}
	if scoped {
		args = []string{"-q", "-n", "add", "-net", "-ifscope", dev, p.Masked().String(), "-interface", dev} // 真机上试通的就是这个写法
	}
	out, err := exec.Command("/sbin/route", args...).CombinedOutput()
	if err != nil {
		return fmt.Errorf("%w：%s", err, strings.TrimSpace(string(out)))
	}
	return nil
}

// routeTable 读现有路由；dev 是我们的网卡。系统为正在用的连接临时克隆的不算：它们不是谁设的路由，
// 官方客户端退出后可能还留一会儿，算进去就会以为路由还在。
func routeTable(dev string) (routes, error) {
	have := routes{all: map[netip.Prefix]bool{}}
	ifc, err := net.InterfaceByName(dev)
	if err != nil {
		return have, fmt.Errorf("读路由表：%w", err)
	}
	rib, err := route.FetchRIB(syscall.AF_UNSPEC, syscall.NET_RT_DUMP2, 0)
	if err != nil {
		return have, fmt.Errorf("读路由表：%w", err)
	}
	msgs, err := route.ParseRIB(syscall.NET_RT_IFLIST2, rib)
	if err != nil {
		return have, fmt.Errorf("读路由表：%w", err)
	}
	for _, m := range msgs {
		rm, ok := m.(*route.RouteMessage)
		if !ok || rm.Flags&unix.RTF_UP == 0 || rm.Flags&(unix.RTF_WASCLONED|unix.RTF_HOST) != 0 {
			continue
		}
		p, ok := routePrefix(rm)
		switch {
		case !ok:
		case rm.Flags&unix.RTF_IFSCOPE == 0:
			have.all[p] = true
		case p == cgnat && rm.Index == ifc.Index:
			have.scoped = true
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
