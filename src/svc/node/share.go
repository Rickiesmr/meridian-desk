// 分享与允许在组网服务里的部分（R-006，K-06）：分享管理页的数据（谁接受了分享、总是允许、最近谁连过）、
// 收回分享的检测、连接记录，以及本机被控期间的限制（单向门 U-7 的 IN_SESSION、U-10 的跳板限制）。
// 允许弹窗本身（排队、60 秒、总是允许）是准入状态机的规则，在 admission 包。
package node

import (
	"context"
	"sort"
	"time"

	"meridiandesk/svc/admission"
	"meridiandesk/svc/direct"
	"meridiandesk/svc/history"
	onet "meridiandesk/svc/net"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/timing"
)

// historyShown 是分享管理页“最近谁连过”最多显示几条。
const historyShown = 50

// sharePage 是 Tailscale 后台里本机那一页：分享、收回分享都在那里做（D-S2-6：软件不存 Tailscale API 密钥）。
// 后台按组网地址找机器。
const sharePage = "https://login.tailscale.com/admin/machines/"

// openRecord 是一个还没结束的会话的连接记录：会话结束（收起提示条）时才知道时长，那时写进 history.jsonl。
type openRecord struct {
	entry history.Entry
	at    time.Time
}

// ---- 被控期间的限制 ----

// danger 是本机接口“危险操作”的共同前提（ipc.proto 文件开头，单向门 U-7）：只接受当前控制台会话里的主界面，
// 而且本机被控期间（任何人控制，含重连宽限、收尾）一律回 IN_SESSION——远程控制者经被控电脑的界面改设置也算在本机操作。
// 返回空表示可以做。
func (n *Node) danger(ctx context.Context) string {
	if !n.consoleAgent(ctx) {
		return "CONSOLE_ONLY"
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	if _, _, ok := n.adm.Controller(); ok {
		return "IN_SESSION"
	}
	return ""
}

// hijackedLocked：本机正被非本人控制（被分享人，或电脑前点了允许的人），含重连宽限和收尾（单向门 U-10）。
// 这时本机这个组网身份就是主人：不让它的界面去连、远程重启、兜底主人的其他电脑，列表只给本机一行。
// 本人自己的电脑、本人配对的 iPhone 控制时不限制。调用方持有 mu。
func (n *Node) hijackedLocked() bool {
	_, how, ok := n.adm.Controller()
	return ok && how != admission.HowOwn && how != admission.HowPhone
}

func (n *Node) hijacked() bool {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.hijackedLocked()
}

// ---- 总是允许和连接记录（准入状态机的动作） ----

// saveAlways 执行 admission.SetAlwaysAllow：存进 trust.json，返回存上没有。写不进去时名单照硬盘上的（重启后就是它），
// 放不放人按更严的来：关的时候状态机里已经关了，这次运行照关算；开的时候由 handleLocked 把状态机退回去。
// 没存上要让电脑前的人知道，见 SetAlwaysAllow（bugfix.md 2026-12-30：原来只记日志，关不掉也不说，重启后又放行）。
func (n *Node) saveAlways(e admission.SetAlwaysAllow) bool {
	if err := n.o.Always.Set(string(e.Person), e.Name, e.On, n.o.Clock.Now()); err != nil {
		n.o.Log.Error("保存总是允许名单出错", "err", err)
		return false
	}
	n.o.Log.Info("总是允许名单变化", "person", string(e.Person), "on", e.On)
	return true
}

// openHistory 执行 admission.Record：会话建立了，先记下开始时间和谁，结束时写盘。调用方持有 mu。
func (n *Node) openHistoryLocked(e admission.Record) {
	n.records[e.ID] = openRecord{at: e.At, entry: history.Entry{At: e.At.UTC().Format(time.RFC3339),
		PersonID: string(e.From.Person), Who: e.From.Name, FromDevice: e.From.Device, How: string(e.How)}}
}

// closeHistoryLocked 在收起提示条时调用：这次请求建立过会话，就写一条连接记录（被拒、无人响应没有 Record，不记）。
func (n *Node) closeHistoryLocked(id admission.RequestID) {
	r, ok := n.records[id]
	if !ok {
		return
	}
	delete(n.records, id)
	r.entry.Seconds = int(n.o.Clock.Now().Sub(r.at) / time.Second)
	if err := n.o.History.Append(r.entry); err != nil {
		n.o.Log.Warn("写连接记录出错", "err", err)
	}
}

// trimHistory 按保留规则裁连接记录，再排下一次（启动时一次，之后每天一次）。
func (n *Node) trimHistory() {
	if err := n.o.History.Trim(n.o.Clock.Now()); err != nil {
		n.o.Log.Warn("裁剪连接记录出错", "err", err)
	}
	n.o.Clock.At(n.o.Clock.Now().Add(timing.HistoryTrimEvery), n.trimHistory)
}

// ---- 收回分享 ----

// checkShares 用这一遍的组网状态看谁的分享被收回了（design.md「收回分享」，R-006 第 5 条）：
// 总是允许名单里的人、正在排队或控制本机的非本人，他的节点都从组网状态里消失了，隔 timing.RevokeConfirm 再看一次还不在，
// 才交给状态机 ShareRevoked（结束会话、撤掉排队、删总是允许）。只在组网 Running（网络图已收到）时比对。
// 会话不等这 5 秒“立即结束”也可以，但对方节点消失时隧道已经不通，画面送不出去；只走一条路，第 4 步的模型不用改。
func (n *Node) checkShares(st onet.State) {
	if !st.LoggedIn {
		return
	}
	now := n.o.Clock.Now()
	seen := map[string]bool{}
	for _, p := range st.Peers {
		seen[p.UserID] = true
	}
	watch := map[admission.PersonID]bool{}
	for _, p := range n.o.Always.List() {
		if !direct.IsPerson(p.PersonID) { // 经公网直连来的人本来就不在组网里，不能当成“收回了分享”（R-036）
			watch[admission.PersonID(p.PersonID)] = true
		}
	}
	n.mu.Lock()
	for _, r := range n.adm.Guests() {
		if !r.Phone && !r.Direct {
			watch[r.Person] = true
		}
	}
	var gone []admission.PersonID
	for p := range n.missing {
		if !watch[p] || seen[string(p)] {
			delete(n.missing, p) // 又看得到了，或者已经不用管了
		}
	}
	for p := range watch {
		if seen[string(p)] {
			continue
		}
		since, ok := n.missing[p]
		switch {
		case !ok:
			n.missing[p] = now
			n.o.Clock.At(now.Add(timing.RevokeConfirm), func() { n.checkShares(n.o.Net.State()) })
		case now.Sub(since) >= timing.RevokeConfirm:
			delete(n.missing, p)
			gone = append(gone, p)
		}
	}
	n.mu.Unlock()
	for _, p := range gone {
		n.o.Log.Info("分享已收回", "person", string(p))
		n.handle(admission.ShareRevoked{Person: p, Now: now})
	}
}

// ---- 本机接口：分享管理页 ----

// GetShares 给分享管理页：这台电脑分享给了谁（组网状态里我分享出去后看得到的人，ShareeNode）、各自是否总是允许、最近的连接记录。
// Tailscale 只告诉我们已经接受的分享；还没接受的邀请只在 Tailscale 后台看得到（Share.state 只有 accepted）。
func (s *ipcServer) GetShares(context.Context, *ipcpb.Empty) (*ipcpb.Shares, error) {
	n := s.n
	st := n.o.Net.State()
	out := &ipcpb.Shares{}
	if st.LoggedIn {
		byID := map[string]*ipcpb.Share{}
		for _, p := range st.Peers {
			if !p.Sharee || p.UserID == st.Self.UserID || byID[p.UserID] != nil {
				continue
			}
			sh := &ipcpb.Share{PersonId: p.UserID, DisplayName: p.UserName, State: "accepted", AlwaysAllow: n.o.Always.Has(p.UserID)}
			byID[p.UserID] = sh
			out.Shares = append(out.Shares, sh)
		}
		sort.Slice(out.Shares, func(i, j int) bool { return out.Shares[i].DisplayName < out.Shares[j].DisplayName })
	}
	rows, err := n.o.History.Recent(historyShown)
	if err != nil {
		n.o.Log.Warn("读连接记录出错", "err", err)
	}
	for _, r := range rows {
		out.History = append(out.History, &ipcpb.HistoryEntry{At: r.At, Who: r.Who, FromDevice: r.FromDevice,
			Seconds: uint32(r.Seconds), How: r.How})
	}
	n.mu.Lock()
	out.Direct = n.directInfoLocked()
	n.mu.Unlock()
	return out, nil
}

// SetAlwaysAllow 是分享管理页上的“总是允许”开关。打开是危险操作（只接受控制台用户、被控期间不行），关闭不是（只会缩小权限）。
// 只能对分享名单里的人打开：防止给一个跟这台电脑毫无关系的用户编号开后门。
func (s *ipcServer) SetAlwaysAllow(ctx context.Context, r *ipcpb.AlwaysAllowMessage) (*ipcpb.Result, error) {
	n := s.n
	name := ""
	if r.On {
		if code := n.danger(ctx); code != "" {
			return &ipcpb.Result{Code: code}, nil
		}
		st := n.o.Net.State()
		for _, p := range st.Peers {
			if p.Sharee && p.UserID == r.PersonId {
				name = p.UserName
			}
		}
		if name == "" {
			return &ipcpb.Result{Code: "NOT_SHARED"}, nil
		}
	}
	n.handle(admission.AlwaysSet{Person: admission.PersonID(r.PersonId), Name: name, On: r.On, Now: n.o.Clock.Now()})
	n.mu.Lock()
	defer n.mu.Unlock()
	// 名单和要的不一样就是没存上。关的时候再存一次：上次关没存上的话状态机里早就是关的，不会再叫我们存
	if n.o.Always.Has(r.PersonId) != r.On &&
		(r.On || !n.saveAlways(admission.SetAlwaysAllow{Person: admission.PersonID(r.PersonId), On: false})) {
		return &ipcpb.Result{Code: "SAVE_FAILED"}, nil
	}
	return &ipcpb.Result{}, nil
}

// SharePageUrl 是“打开分享页”：Tailscale 后台里本机那一页，在那里点“分享”发邀请（D-S2-6）。
func (s *ipcServer) SharePageUrl(context.Context, *ipcpb.Empty) (*ipcpb.UrlReply, error) {
	st := s.n.o.Net.State()
	if !st.LoggedIn {
		return &ipcpb.UrlReply{}, nil
	}
	return &ipcpb.UrlReply{Url: sharePage + st.Self.Addr}, nil
}
