// 本机开着的代理软件虚拟网卡（R-030；2026-12-11 用户问 Clash Verge 虚拟网卡模式下的网络问题）。
// 虚拟网卡（TUN）模式把全部流量接进代理：组网打洞用的 UDP 包被送进代理，连接只能绕中继或干脆连不上。
// 软件不改别人的配置，只认出来，让设备页提醒用户在代理软件里把组网地址设成直连。
// 认法：按网卡名。Clash Verge Rev 的默认网卡叫 Mihomo（旧版 Meta / Clash），sing-box 系（v2rayN 的 singbox_tun 等）、
// xray、NekoRay、Hiddify 的网卡名都以软件名开头。放弃了“看默认路由走哪块网卡”：要按系统分别读路由表，
// 而这些软件开 TUN 时默认路由就在它们自己的网卡上，名字已经够认。Mac 的网卡都叫 utunN，名字认不出是谁的，暂不检测。
package guard

import (
	"net"
	"strings"
)

// proxyTunPrefixes 是代理软件虚拟网卡名的开头（不分大小写）。
var proxyTunPrefixes = []string{"mihomo", "meta", "clash", "sing-box", "singbox", "xray", "v2ray", "nekoray", "hiddify"}

// MatchProxyTun 从开着的网卡名里挑出第一块代理软件的虚拟网卡，没有时返回空。
// 名字要以 proxyTunPrefixes 之一开头，且紧跟的不是小写字母：Mihomo、singbox_tun、HiddifyTunnel 算，Metadata Adapter 不算。
func MatchProxyTun(names []string) string {
	for _, name := range names {
		lower := strings.ToLower(name)
		for _, p := range proxyTunPrefixes {
			if !strings.HasPrefix(lower, p) {
				continue
			}
			if rest := name[len(p):]; rest == "" || rest[0] < 'a' || rest[0] > 'z' {
				return name
			}
		}
	}
	return ""
}

// ProxyTun 看本机开着（up）的网卡里有没有代理软件的虚拟网卡，返回网卡名或空。读不到网卡列表时当作没有：宁可漏提醒。
func ProxyTun() string {
	ifs, err := net.Interfaces()
	if err != nil {
		return ""
	}
	names := make([]string, 0, len(ifs))
	for _, i := range ifs {
		if i.Flags&net.FlagUp != 0 {
			names = append(names, i.Name)
		}
	}
	return MatchProxyTun(names)
}
