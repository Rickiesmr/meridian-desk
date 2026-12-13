//go:build !windows

// Mac 上没有“忽略默认路由”这回事，内嵌 tailscale 也按路由选网卡（specs/005 只管 Windows）：空实现，永远不加路由。
package vpnbypass

// System 是本机的路由表。
type System struct{}

// Gateways 见 Table：非 Windows 永远没有绕行网关。
func (System) Gateways() (v4, v6 *Gateway, err error) { return nil, nil, nil }

// Add 见 Table。
func (System) Add(Route) error { return nil }

// Delete 见 Table。
func (System) Delete(Route) error { return nil }
