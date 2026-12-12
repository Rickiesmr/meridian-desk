// 定时测延迟（主界面对齐原型，R-008）：列表行上写“直连 12 毫秒”、检查器画最近一分钟的延迟曲线，都要持续的延迟数据；
// 组网状态里只有直连 / 中继，没有延迟，要自己 ping。
package node

import (
	"context"
	"maps"
	"sync"
	"time"

	onet "meridiandesk/svc/net"
)

// latencySamples 是检查器曲线的点数：每 5 秒一个，正好一分钟（ipc.proto Link.latency_samples）。
const latencySamples = 12

// sampleLatency 每 every 对每台在线、协议说得通的电脑 ping 一次（并行，各 3 秒超时），结果记进 pings（连接方式随之刷新，
// 和“重新检测”同一份）和 samples，然后推一次设备列表。用系统时钟而不是 n.o.Clock：这是测量，不是会话计时，
// 不该随验收测试的假时钟一跳几小时（验收测试构建默认不开，见 Options.LatencyEvery）。
func (n *Node) sampleLatency(ctx context.Context, every time.Duration) {
	t := time.NewTicker(every)
	defer t.Stop()
	var relay relayWatch // 长时间中继换端口（repunch.go），只在这个协程里用
	for {
		select {
		case <-ctx.Done():
			return
		case <-t.C:
		}
		n.mu.Lock()
		var nodes []onet.Node
		live := map[string]bool{}
		for id, p := range n.peers {
			live[id] = true
			if p.node.Online && p.minApp == "" && !p.upgradeSelf {
				nodes = append(nodes, p.node)
			}
		}
		for id := range n.samples { // 离开组网、下线的电脑不留采样，重新上线后从头画
			if !live[id] {
				delete(n.samples, id)
			}
		}
		n.mu.Unlock()
		if len(nodes) == 0 {
			continue
		}
		var wg sync.WaitGroup
		for _, nd := range nodes {
			wg.Add(1)
			go func(nd onet.Node) {
				defer wg.Done()
				pctx, cancel := context.WithTimeout(ctx, 3*time.Second)
				defer cancel()
				r, err := n.o.Net.Ping(pctx, nd.Addr)
				if err != nil {
					return // 没 ping 通不画点：曲线断开比画一个假的 0 诚实
				}
				n.mu.Lock()
				n.pings[nd.ID] = pingResult{PingResult: r, at: n.o.Clock.Now()}
				s := append(n.samples[nd.ID], uint32(r.Latency/time.Millisecond))
				if len(s) > latencySamples {
					s = s[len(s)-latencySamples:]
				}
				n.samples[nd.ID] = s
				n.mu.Unlock()
			}(nd)
		}
		wg.Wait()
		n.pushDevices()
		n.mu.Lock()
		pings := maps.Clone(n.pings)
		n.mu.Unlock()
		if p, ok := relay.due(n.o.Clock.Now(), n.o.Net.State().Self, nodes, pings); ok {
			n.repunch(p)
		}
	}
}

// repunch 为一直中继的 p 换本地端口重新打洞（repunch.go），记一行日志：用户问“为什么又直连了 / 为什么断了几秒”时看得到。
func (n *Node) repunch(p onet.Node) {
	port, err := n.o.Net.Repunch()
	if err != nil {
		n.o.Log.Warn("换端口重新打洞失败", "for", p.Name, "err", err)
		return
	}
	n.o.Log.Info("到这台电脑连续中继 3 分钟以上、两头都有公网 IPv6，换本地端口重新打洞（路上路由器的连接记录可能坏了）",
		"for", p.Name, "port", port)
}
