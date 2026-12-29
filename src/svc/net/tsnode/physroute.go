// Mac 开着全隧道 VPN 时，组网的连接固定走 Wi-Fi / 网线（specs/005 R-506）。
//
// Tailscale 在 Mac 上把自己的套接字绑在“默认路由所在的网卡”上，VPN 接管默认路由后就绑到了 VPN 上：
// 直连用的公网 IPv6 不通，找中继也按 VPN 出口的位置找（2026-12-29 用户的 Mac，IKEv2 的 ipsec0，被带到美国达拉斯）。
// 和 Windows 不同，Mac 上绑物理网卡就能绕开（实测），所以不加路由，只告诉 Tailscale 默认网卡是哪块；别的程序照旧走 VPN。
//
// 这个文件只做跟平台无关的选择；读路由表、试通不通在 physroute_darwin.go。
package tsnode

import "time"

// physRecheck 是 VPN 开着时多久重新试一次物理网卡通不通。
const physRecheck = time.Minute

// physIface 是一块有自己默认网关的物理网卡。
type physIface struct {
	name   string
	index  int
	v4, v6 bool // 哪个地址族有网关
}

// physPicker 决定组网的套接字绑哪块网卡，记着上次选了什么。不是并发安全的，由一个协程调用。
type physPicker struct {
	// reach 试从这块网卡直接出去能不能连上中继服务器
	reach func(physIface) bool

	name    string // 现在告诉 Tailscale 的网卡；空是还没插手，由它自己选
	phys    string // 试过的是哪块物理网卡
	ok      bool   // 最近一次试的结果
	fails   int
	checked time.Time
}

// pick 返回该用哪块网卡，空是不用插手。def 是系统默认路由所在的网卡（没有是空），tunnel 是它是不是 VPN 这类隧道，
// phys 是有自己网关的物理网卡。
func (p *physPicker) pick(def string, tunnel bool, phys []physIface, now time.Time) string {
	if !tunnel && def != "" {
		// 没开 VPN：从没插过手就一直不插手；插过手的要跟着系统走，那个入口只能改、不能撤回
		p.phys, p.fails = "", 0
		if p.name != "" {
			p.name = def
		}
		return p.name
	}
	best, found := p.choose(phys)
	if !found {
		if p.name != "" && def != "" {
			p.name = def
		}
		return p.name
	}
	if best.name != p.phys || now.Sub(p.checked) >= physRecheck {
		first := best.name != p.phys
		p.phys, p.checked = best.name, now
		if p.reach(best) {
			p.ok, p.fails = true, 0
		} else if p.fails++; first || p.fails >= 2 {
			p.ok = false // 用着的偶尔一次没通不换：换网卡会让正在进行的远程断一下
		}
	}
	switch {
	case p.ok:
		p.name = best.name
	case p.name != "" && def != "":
		p.name = def // 只有 VPN 出得去的网络（酒店、公司内网）：退回走 VPN，至少还能用中继
	}
	return p.name
}

// choose 挑一块物理网卡：正用着的还在就不换；否则两个地址族都有网关的优先，再按系统编号从小到大。
func (p *physPicker) choose(phys []physIface) (best physIface, found bool) {
	for _, c := range phys {
		if c.name == p.phys {
			return c, true
		}
		both, bestBoth := c.v4 && c.v6, best.v4 && best.v6
		if !found || (both && !bestBoth) || (both == bestBoth && c.index < best.index) {
			best, found = c, true
		}
	}
	return best, found
}
