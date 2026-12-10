// 盯着本机两件会挡住远程的事，变了推给账号订阅：
//   - Tailscale 官方客户端（D-11）：开着时向导第 1 步提示先退出，退出后“这里会自动继续”靠这里推一次账号状态；
//   - 代理软件的虚拟网卡（R-030）：开着时设备页顶上提醒在代理软件里把组网地址设成直连，关掉后提醒自己消失。
package node

import (
	"context"
	"time"
)

// localEvery 是 Options.LocalEvery 为 0 时的间隔：用户在托盘点了退出、关了虚拟网卡，界面三秒内跟上。
const localEvery = 3 * time.Second

// watchOfficial 定时问 Options.OfficialClient 和 Options.ProxyTun，任一结果变了就推给账号订阅。两个都没设时什么都不做。
func (n *Node) watchOfficial(ctx context.Context) {
	if n.o.OfficialClient == nil && n.o.ProxyTun == nil {
		return
	}
	every := n.o.LocalEvery
	if every <= 0 {
		every = localEvery
	}
	t := time.NewTicker(every)
	defer t.Stop()
	for {
		changed := false
		if n.o.OfficialClient != nil {
			v := n.o.OfficialClient()
			changed = n.official.Swap(v) != v
		}
		if n.o.ProxyTun != nil {
			v := n.o.ProxyTun()
			old, _ := n.proxyTun.Swap(v).(string)
			changed = changed || old != v
		}
		if changed {
			n.pushAccount()
		}
		select {
		case <-ctx.Done():
			return
		case <-t.C:
		}
	}
}
