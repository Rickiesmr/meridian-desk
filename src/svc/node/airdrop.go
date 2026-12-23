// 远程时暂停 Mac 的隔空投送接口（R-045）：本机正在控制别人、或正被别人控制时暂停，都结束后还回去。
// 为什么要停、怎么停在 guard/awdl.go；这里只管“什么时候”。
package node

import "context"

// streamingLocked：本机此刻有没有画面在走——正被控制（会话中、重连宽限、收尾中），或正在控制别人（对方放行以后）。调用方持有 mu。
func (n *Node) streamingLocked() bool {
	if _, ok := n.adm.Attached(); ok {
		return true
	}
	for _, o := range n.outgoing {
		if o.granted {
			return true
		}
	}
	return false
}

// sessionsChanged 叫醒 watchAirDrop：会话开始、结束，或者开关改了。不会阻塞，持有 mu 时也能调。
func (n *Node) sessionsChanged() {
	select {
	case n.sessionPoke <- struct{}{}:
	default: // 已经有一次没处理的，它会读到最新的样子
	}
}

// watchAirDrop 跟着会话暂停、恢复隔空投送接口，直到 ctx 结束；返回前一定还回去。
// 单独一个协程：开关接口要起系统命令，不能放在持有 mu 的状态机里做，也不能两次并着做。
// 这里只说“要不要停”；是不是真停了看走不走 Wi-Fi，会话中途还会变，日志由 guard 在真的关、开接口时记。
func (n *Node) watchAirDrop(ctx context.Context) {
	if n.o.PauseAirDrop == nil {
		return
	}
	set := func(on bool) {
		if err := n.o.PauseAirDrop(on); err != nil {
			n.o.Log.Warn("暂停或恢复隔空投送接口出错", "on", on, "err", err)
		}
	}
	paused := false
	defer func() {
		if paused {
			set(false)
		}
	}()
	for {
		n.mu.Lock()
		want := n.settings.PauseAirDrop && n.streamingLocked()
		n.mu.Unlock()
		if want != paused {
			set(want)
			paused = want
		}
		select {
		case <-ctx.Done():
			return
		case <-n.sessionPoke:
		}
	}
}
