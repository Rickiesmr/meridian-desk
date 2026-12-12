// 推流进程起不来时告诉本机主人原因，端口被占的那种在端口空出来后自动重拉（需求 003 R-041）。
// 2026-12-12 用户的 Mac 上另装的 Homebrew Sunshine 占着推流端口：我们的推流进程两秒就退出，三次后守护停下，
// 向导只显示“缺少权限”（推流进程没回报过辅助功能），用户看不出该去退出另一个 Sunshine。
package node

import (
	"context"
	"time"

	"meridiandesk/svc/daemon"
)

// hostProblem 是 ipc Settings.host_problem：推流进程在跑、在等登录或没守护时为空。
func (n *Node) hostProblem() string {
	if n.host == nil {
		return ""
	}
	phase := n.host.Phase()
	if phase == daemon.Up || phase == daemon.Held {
		return ""
	}
	if n.o.StreamPortTaken != nil {
		if _, taken := n.o.StreamPortTaken(); taken {
			return "port_busy"
		}
	}
	if phase == daemon.Down {
		return "down"
	}
	return ""
}

// watchStreamPort 每 5 秒看一次：守护因为端口被占停下后，端口空出来就像远程重启那样清零重拉，本机主人不用再做什么。
// 只在守护停下（Down）时查端口：在跑时端口是自己的；在等重拉（Starting）时守护自己会再试。
func (n *Node) watchStreamPort(ctx context.Context) {
	if n.host == nil || n.o.StreamPortTaken == nil {
		return
	}
	t := time.NewTicker(5 * time.Second)
	defer t.Stop()
	sawTaken := false
	for {
		select {
		case <-ctx.Done():
			return
		case <-t.C:
		}
		if n.host.Phase() != daemon.Down {
			sawTaken = false
			continue
		}
		port, taken := n.o.StreamPortTaken()
		switch {
		case taken && !sawTaken:
			n.o.Log.Warn("推流端口被别的程序占着（常见：另装的 Sunshine），它退出后自动重拉推流进程", "port", port)
			sawTaken = true
		case !taken && sawTaken:
			n.o.Log.Info("推流端口空出来了，重拉推流进程")
			sawTaken = false
			n.host.RemoteRestart()
		}
	}
}
