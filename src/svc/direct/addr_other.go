//go:build !windows

package direct

import "net/netip"

// PublicIPv6 在 Mac 上还没做（R-036 待复核：要区分 macOS 的临时地址，SIOCGIFAFLAG_IN6 的 IN6_IFF_TEMPORARY），先当没有：
// 分享管理页照实写“这台电脑没有公网 IPv6 地址”，不会给出一个明天就失效的连接码。
func PublicIPv6() (netip.Addr, bool) { return netip.Addr{}, false }
