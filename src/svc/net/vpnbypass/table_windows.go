//go:build windows

// Windows 的系统路由表（specs/005 R-501、R-504）。用 winipcfg（tailscale 依赖里现成的 wireguard-windows）
// 调 GetIpInterfaceTable / GetIpForwardTable2 / CreateIpForwardEntry2，不起 route.exe、netsh 子进程。
package vpnbypass

import (
	"errors"
	"fmt"

	"golang.org/x/sys/windows"
	"golang.zx2c4.com/wireguard/windows/tunnel/winipcfg"
)

// routeMetric 是我们加的路由的跃点：目标都是单地址，最长前缀优先，跃点只在同一目标有多条时起作用。
const routeMetric = 3

// System 是本机的路由表。
type System struct{}

// Gateways 见 Table：找“忽略默认路由”打开、已连接的网卡上留着的默认路由，跃点最小的那条。
func (System) Gateways() (v4, v6 *Gateway, err error) {
	if v4, err = gateway(windows.AF_INET); err != nil {
		return nil, nil, err
	}
	if v6, err = gateway(windows.AF_INET6); err != nil {
		return nil, nil, err
	}
	return v4, v6, nil
}

func gateway(fam winipcfg.AddressFamily) (*Gateway, error) {
	ifs, err := winipcfg.GetIPInterfaceTable(fam)
	if err != nil {
		return nil, fmt.Errorf("读网卡表：%w", err)
	}
	ignored := map[winipcfg.LUID]uint32{} // LUID → 网卡跃点
	for i := range ifs {
		if ifs[i].DisableDefaultRoutes && ifs[i].Connected {
			ignored[ifs[i].InterfaceLUID] = ifs[i].Metric
		}
	}
	if len(ignored) == 0 {
		return nil, nil
	}
	routes, err := winipcfg.GetIPForwardTable2(fam)
	if err != nil {
		return nil, fmt.Errorf("读路由表：%w", err)
	}
	var best *Gateway
	bestMetric := ^uint32(0)
	for i := range routes {
		r := &routes[i]
		ifMetric, ok := ignored[r.InterfaceLUID]
		if !ok || r.DestinationPrefix.PrefixLength != 0 || r.Loopback {
			continue
		}
		nh := r.NextHop.Addr()
		if !nh.IsValid() || nh.IsUnspecified() {
			continue // 没有网关的“默认路由”（点对点链路）经不过去
		}
		iface, err := r.InterfaceLUID.Interface()
		if err != nil || iface.OperStatus != winipcfg.IfOperStatusUp || iface.Type == winipcfg.IfTypeSoftwareLoopback {
			continue
		}
		if m := r.Metric + ifMetric; m < bestMetric {
			bestMetric = m
			best = &Gateway{If: uint64(r.InterfaceLUID), NextHop: nh}
		}
	}
	return best, nil
}

// Add 见 Table。
func (System) Add(r Route) error {
	err := winipcfg.LUID(r.If).AddRoute(r.Dst, r.NextHop, routeMetric)
	if errors.Is(err, windows.ERROR_OBJECT_ALREADY_EXISTS) {
		return ErrExists
	}
	return err
}

// Delete 见 Table。
func (System) Delete(r Route) error {
	err := winipcfg.LUID(r.If).DeleteRoute(r.Dst, r.NextHop)
	if errors.Is(err, windows.ERROR_NOT_FOUND) || errors.Is(err, windows.ERROR_FILE_NOT_FOUND) {
		return nil
	}
	return err
}
