// 长时间中继时换端口重新打洞（用户 2026-12-11 同意加，R-008）。起因：Rickie 到 23 楼 DESKTOP-4L4MS43 一直中继，查到是 23 楼
// OpenWrt 路由器开着流量卸载，41641↔41641 这条连接的记录卡在“未回复 + 已卸载”，被双方每几秒的探测不停刷新、永不过期，
// 路由器一直拒收 Rickie 的包；删掉记录立刻直连。我们改不了别人的路由器，但换一个本地端口就是一条新连接，绕开坏记录
// （net.Tailnet.Repunch，Tailscale 补丁 repunch-port）。
package node

import (
	"time"

	onet "meridiandesk/svc/net"
)

const (
	// repunchAfter：连续中继多久才换。打洞正常时十几秒内就直连；3 分钟足够排除刚上线、刚换网络的过渡。
	repunchAfter = 3 * time.Minute
	// repunchCooldown：两次换端口至少隔多久。换一次所有电脑的直连都要重建几秒，不能频繁。
	repunchCooldown = 10 * time.Minute
	// pingFreshFor：采样结果多新才算数。定时采样每 5 秒一次（Options.LatencyEvery），超时没回的不记。
	pingFreshFor = 15 * time.Second
)

// relayWatch 记每台电脑从什么时候起一直走中继。只在采样协程里用（sampleLatency），不加锁。
type relayWatch struct {
	since map[string]time.Time // 按节点编号：这一段连续中继从什么时候开始
	tried map[string]bool      // 为它换过端口了：它直连过一次以前不再为它换，换了没用也只折腾一次
	last  time.Time            // 上次换端口的时间
}

// due 按这一轮采样看要不要换端口，要换时返回为了哪台电脑。条件全部满足才换：
//   - 本机和它都公布了公网 IPv6：两头 IPv6 都在时打洞本该通；纯 IPv4、对称 NAT 下的中继换端口也没用，不折腾；
//   - 它在线，最近一次采样（pingFreshFor 内）走中继，并且已经连续中继 repunchAfter 以上；
//   - 还没为它换过（它直连过一次后清掉），离上次换端口超过 repunchCooldown。
//
// 不要求“另有一台电脑是直连的”：只有两台电脑的用户同样会碰到坏掉的连接记录；代价有上限（每台最多一次、10 分钟一次）。
func (w *relayWatch) due(now time.Time, self onet.Node, peers []onet.Node, pings map[string]pingResult) (onet.Node, bool) {
	if w.since == nil {
		w.since, w.tried = map[string]time.Time{}, map[string]bool{}
	}
	present := map[string]bool{}
	var stuck []onet.Node
	for _, p := range peers {
		present[p.ID] = true
		r, ok := pings[p.ID]
		if !p.Online || !ok || now.Sub(r.at) > pingFreshFor {
			delete(w.since, p.ID) // 没有新采样就不知道路怎么走，重新计时
			continue
		}
		if r.Direct {
			delete(w.since, p.ID)
			delete(w.tried, p.ID)
			continue
		}
		if _, ok := w.since[p.ID]; !ok {
			w.since[p.ID] = now
		}
		stuck = append(stuck, p)
	}
	for id := range w.since { // 离开组网的电脑不留
		if !present[id] {
			delete(w.since, id)
			delete(w.tried, id)
		}
	}
	if !self.PublicV6 || (!w.last.IsZero() && now.Sub(w.last) < repunchCooldown) {
		return onet.Node{}, false
	}
	for _, p := range stuck {
		if p.PublicV6 && !w.tried[p.ID] && now.Sub(w.since[p.ID]) >= repunchAfter {
			w.tried[p.ID], w.last = true, now
			return p, true
		}
	}
	return onet.Node{}, false
}
