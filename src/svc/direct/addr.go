// 判断一个 IPv6 地址能不能当公网直连的入口地址（R-036）：要全球单播，排除 Teredo、6to4 这类隧道地址，
// 排除 Tailscale、虚拟机、WSL 这类虚拟网卡（对方从公网连不到它们）。各系统怎么列地址在 addr_windows.go、addr_other.go。
package direct

import (
	"net/netip"
	"strings"
)

// teredo、sixToFour 是隧道地址：不是这台电脑自己的公网地址，从外面连进来多半不通。
var (
	teredo    = netip.MustParsePrefix("2001::/32")
	sixToFour = netip.MustParsePrefix("2002::/16")
	global    = netip.MustParsePrefix("2000::/3")
)

// Usable 说一个地址能不能放进连接码：全球单播 2000::/3，不是隧道地址。
func Usable(a netip.Addr) bool {
	return a.Is6() && !a.Is4In6() && global.Contains(a) && !teredo.Contains(a) && !sixToFour.Contains(a)
}

// virtualAdapter 认出不该用的网卡：Tailscale、本软件的组网网卡、Hyper-V / WSL 的虚拟交换机、虚拟机软件。
// 它们的地址从外面连不进来，或者连进来的是虚拟机不是这台电脑。
func virtualAdapter(name string) bool {
	n := strings.ToLower(name)
	for _, k := range []string{"tailscale", "meridian", "meridiandesk", "vethernet", "hyper-v", "vmware", "virtualbox", "loopback", "wsl"} {
		if strings.Contains(n, k) {
			return true
		}
	}
	return false
}
