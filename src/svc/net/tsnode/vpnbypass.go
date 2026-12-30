// 组网流量绕过本机全隧道 VPN 的接线（specs/005）：从网络图取“对方电脑的公网端点”和“中继服务器地址”，
// 交给 vpnbypass 维护单地址路由。计算和路由表读写都在 net/vpnbypass，这里只管什么时候跑、取哪些地址。
package tsnode

import (
	"context"
	"net/netip"
	"path/filepath"
	"time"

	"tailscale.com/types/logger"
	"tailscale.com/types/netmap"

	"meridiandesk/svc/net/vpnbypass"
)

// bypassEvery 是没有网络图通知时的检查间隔：VPN 连上、断开不会产生网络图通知，靠它在 15 秒内跟上（R-503）。
const bypassEvery = 15 * time.Second

// bypassMinGap 是两次同步之间最少隔多久：组网状态通知很密（每次收发统计都算），不必每次都读一遍路由表。
const bypassMinGap = 2 * time.Second

// runVPNBypass 一直跑到 ctx 结束；结束时删掉自己加的路由。kick 收到信号时（网络图可能变了）尽快同步一次。
func (n *Node) runVPNBypass(ctx context.Context, stateDir string, logf logger.Logf, kick <-chan struct{}) {
	path := filepath.Join(stateDir, vpnbypass.StateFile)
	s := &vpnbypass.Syncer{T: vpnbypass.System{}, Owned: vpnbypass.LoadOwned(path), Save: vpnbypass.SaveTo(path)}
	// 上次异常退出（或重启电脑前）留下的先清掉再按现在的重加：重启过的话系统里已经没有它们了，不能当还在（R-504）
	if k, err := s.Clear(); k > 0 || err != nil {
		logf("绕过本机 VPN：清掉上次留下的 %d 条路由，err=%v", k, err)
	}
	t := time.NewTicker(bypassEvery)
	defer t.Stop()
	var last vpnbypass.Result
	var lastErr string
	var lastRun time.Time
	for {
		if time.Since(lastRun) >= bypassMinGap {
			lastRun = time.Now()
			res, err := s.Sync(bypassTargets(liveNetMap(n.lb)))
			errText := ""
			if err != nil {
				errText = err.Error()
			}
			// 只在有变化时记：条数、两个地址族有没有绕行网关；不写地址（R-505）
			if res.Added > 0 || res.Removed > 0 || res.HasV4 != last.HasV4 || res.HasV6 != last.HasV6 || errText != lastErr {
				logf("绕过本机 VPN：IPv4 网关=%v IPv6 网关=%v，加 %d 条、删 %d 条，现有 %d 条，err=%v",
					res.HasV4, res.HasV6, res.Added, res.Removed, res.Owned, err)
			}
			last, lastErr = res, errText
		}
		select {
		case <-ctx.Done():
			k, err := s.Clear()
			logf("绕过本机 VPN：服务退出，删掉 %d 条路由，err=%v", k, err)
			return
		case <-t.C:
		case <-kick:
		}
	}
}

// netMaps 是取网络图的两个入口，单独拎出来好在测试里换成假的。
type netMaps interface {
	NetMap() *netmap.NetworkMap
	NetMapWithPeers() *netmap.NetworkMap
}

// liveNetMap 取对方地址是最新的网络图。不能用 NetMap()：对方换地址时服务器只推增量，NetMap() 里的 Peers 停在上次整份下发时，
// 新地址就没有绕行路由，直连断了回不来、一直中继，重启才好（用户 2026-12-30；公司电脑的临时 IPv6 每天换一次）。
func liveNetMap(m netMaps) *netmap.NetworkMap { return m.NetMapWithPeers() }

// bypassTargets 取要绕行的地址：对方电脑公布的端点、中继服务器的 IPv4/IPv6（R-502）。是否公网由 vpnbypass 筛。
func bypassTargets(nm *netmap.NetworkMap) []netip.Addr {
	if nm == nil {
		return nil
	}
	var out []netip.Addr
	for _, p := range nm.Peers {
		eps := p.Endpoints()
		for i := range eps.Len() {
			out = append(out, eps.At(i).Addr())
		}
	}
	if nm.DERPMap != nil {
		for _, r := range nm.DERPMap.Regions {
			if r == nil {
				continue
			}
			for _, d := range r.Nodes {
				for _, s := range []string{d.IPv4, d.IPv6} {
					if a, err := netip.ParseAddr(s); err == nil {
						out = append(out, a)
					}
				}
			}
		}
	}
	return out
}
