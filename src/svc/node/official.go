// 盯着本机的 Tailscale 官方客户端（D-11）：开着时向导第 1 步提示先退出，退出后“这里会自动继续”靠这里推一次账号状态。
package node

import (
	"context"
	"time"
)

// officialEvery 是问官方客户端在不在跑的间隔：用户在托盘点了退出，向导三秒内跟上。
const officialEvery = 3 * time.Second

// watchOfficial 定时问 Options.OfficialClient，结果变了就推给账号订阅。没设 OfficialClient 时什么都不做。
func (n *Node) watchOfficial(ctx context.Context) {
	if n.o.OfficialClient == nil {
		return
	}
	t := time.NewTicker(officialEvery)
	defer t.Stop()
	for {
		if v := n.o.OfficialClient(); n.official.Swap(v) != v {
			n.pushAccount()
		}
		select {
		case <-ctx.Done():
			return
		case <-t.C:
		}
	}
}
