// 到每台电脑的连接方式从什么时候开始（R-008，用户 2026-12-29：“刚连上的过渡期改成显示「正在建立直连」”）。
// 刚上线、对方刚重启时两边要先找直连的路，这几秒到半分钟数据经中继走。界面那时写“中继”会让人以为就这样了、去重启软件。
// 顺带把变化记进日志：tailscaled 只记“改走直连”，不记“掉回中继”，用户问“为什么变中继了”时查不到是几点开始的。
package node

import (
	"log/slog"
	"time"

	onet "meridiandesk/svc/net"
)

// settleFor：没有直连多久以内算“正在建立直连”。这台开发机 34 次启动里 31 次在 3～28 秒内直连（bugfix.md 2026-12-29）。
const settleFor = 30 * time.Second

// linkState 是到一台电脑现在的连接方式和它开始的时间。
type linkState struct {
	direct bool
	since  time.Time
}

// linkWatch 按节点编号记连接方式，零值可用。调用方持有 Node.mu。
type linkWatch map[string]linkState

// note 记下 nd 此刻是不是直连，返回要不要显示成“正在建立直连”：没有直连，而且从直连掉下来（或刚上线）还不到 settleFor。
func (w *linkWatch) note(log *slog.Logger, nd onet.Node, direct bool, relay string, now time.Time) (settling bool) {
	if *w == nil {
		*w = linkWatch{}
	}
	old, ok := (*w)[nd.ID]
	if !ok || old.direct != direct {
		args := []any{"for", nd.Name, "direct", direct, "relay", relay}
		if ok {
			args = append(args, "after_seconds", int(now.Sub(old.since).Seconds()))
		}
		log.Info("到这台电脑的连接方式", args...)
		old = linkState{direct: direct, since: now}
		(*w)[nd.ID] = old
	}
	return !direct && now.Sub(old.since) < settleFor
}

// forget 在那台电脑离线时调：再上线从头算。
func (w linkWatch) forget(id string) { delete(w, id) }
