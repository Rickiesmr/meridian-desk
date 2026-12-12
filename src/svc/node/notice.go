// 掉线和过期提醒（R-013，K-10；design.md「发现与设备列表」最后两句、「K-10 设计补充」）。
// 每台电脑自己从组网状态判断：我的电脑里谁离线超过 10 分钟、本机组网登录是不是 14 天内过期，
// 判出来就经 WatchHost 推给后台模式弹通知（HostEvent.notice）。被分享人的组网里看不到主人的其他电脑，自然收不到。
package node

import (
	"fmt"
	"math"
	"time"

	onet "meridiandesk/svc/net"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/timing"
)

// tailscaleMachines 是 Tailscale 后台的设备页：在那里给这台电脑关闭密钥过期（R-013“给出去后台关闭过期的链接”）。
const tailscaleMachines = "https://login.tailscale.com/admin/machines"

// alerts 是提醒的判断状态，只在 n.mu 下读写。
type alerts struct {
	seenOnline map[string]bool      // 这次运行里见过在线的我的电脑：只提醒“看着它掉线”的，开机时早就离线的不提醒
	offSince   map[string]time.Time // 看到它离线的时刻
	offSent    map[string]bool      // 这次离线已经提醒过
	expirySent time.Time            // 已经为这个过期时间提醒过（换了过期时间会再提醒一次）
	expiryAt   time.Time            // 已经为这个过期时间登记了“到 14 天时再查”的计时器
}

// checkAlerts 按组网状态 st 和此刻的时钟判断要不要弹通知。组网状态一变（Discover 末尾，用那一遍的状态）和计时器到点
// （alertTimer，读最新状态）时调。
func (n *Node) checkAlerts(st onet.State) {
	now := n.o.Clock.Now()
	n.mu.Lock()
	defer n.mu.Unlock()
	a := &n.alerts
	if a.seenOnline == nil {
		a.seenOnline, a.offSince, a.offSent = map[string]bool{}, map[string]time.Time{}, map[string]bool{}
	}
	var out []*ipcpb.Notice
	if st.LoggedIn {
		present := map[string]bool{}
		for _, p := range st.Peers {
			if !n.myComputer(st, p) {
				continue
			}
			present[p.ID] = true
			switch {
			case p.Online:
				a.seenOnline[p.ID] = true
				delete(a.offSince, p.ID)
				delete(a.offSent, p.ID)
			case a.seenOnline[p.ID] && !a.offSent[p.ID]:
				since, ok := a.offSince[p.ID]
				if !ok {
					since = now
					a.offSince[p.ID] = since
					n.o.Clock.At(since.Add(timing.OfflineNotice), n.alertTimer)
				}
				if now.Sub(since) >= timing.OfflineNotice {
					a.offSent[p.ID] = true
					out = append(out, offlineNotice(p))
				}
			}
		}
		for id := range a.seenOnline { // 从组网里删掉了的设备不再记
			if !present[id] {
				delete(a.seenOnline, id)
				delete(a.offSince, id)
				delete(a.offSent, id)
			}
		}
		if exp := st.KeyExpiry; !exp.IsZero() && !exp.Equal(a.expirySent) {
			if from := exp.Add(-timing.KeyExpiryNotice); !now.Before(from) {
				a.expirySent = exp
				out = append(out, expiryNotice(exp, now))
			} else if !exp.Equal(a.expiryAt) {
				a.expiryAt = exp
				n.o.Clock.At(from, n.alertTimer)
			}
		}
	}
	for _, x := range out {
		n.o.Log.Info("弹通知", "kind", x.Kind, "target", x.Target)
		n.hostSubs.send(&ipcpb.HostEvent{Event: &ipcpb.HostEvent_Notice{Notice: x}})
	}
}

// alertTimer 是计时器到点时的回调：组网状态可能一直没变（真的 tailscaled 不会因为时间流逝推状态），按最新状态再判一次。
func (n *Node) alertTimer() { n.checkAlerts(n.o.Net.State()) }

// myComputer：设备列表“我的电脑”里的另一台、装了一体远控的电脑（握手成功过，在对端缓存里；同一安装的旧节点不算）。
// iPhone、没装一体远控的设备、分享给我的电脑都不提醒。
func (n *Node) myComputer(st onet.State, p onet.Node) bool {
	if p.ID == st.Self.ID || p.Shared || p.UserID != st.Self.UserID {
		return false
	}
	e, ok := n.o.Peers.Get(p.ID)
	return ok && e.InstallID != n.o.InstallID
}

func offlineNotice(p onet.Node) *ipcpb.Notice {
	return &ipcpb.Notice{Kind: "offline", Title: fmt.Sprintf("%s 离线了", p.Name),
		Text:   "已离线超过 10 分钟。可能关机、断网或睡眠；它重新上线后会自动出现在列表里。",
		Target: p.ID}
}

// expiryNotice 的天数向上取整：还剩 13.5 天写“14 天后”，和 Tailscale 后台的说法一致。
func expiryNotice(exp, now time.Time) *ipcpb.Notice {
	days := int(math.Ceil(exp.Sub(now).Hours() / 24))
	title := fmt.Sprintf("本机的组网登录 %d 天后过期", days)
	if days <= 0 {
		title = "本机的组网登录已经过期"
	}
	return &ipcpb.Notice{Kind: "key_expiry", Title: title,
		Text:   "到期后这台电脑会掉出组网、别人连不上。去 Tailscale 后台给这台电脑关闭过期，就不用再管了。",
		Target: tailscaleMachines}
}
