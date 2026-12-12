// 掉线和过期提醒的单元测试（node/notice.go，R-013，K-10）。端到端的在 tests/acceptance/test_network.py（T-R013-1～2）
// 和 test_reminders_extra.py；这里覆盖假组网造不出来的情况：组网状态一直不变、只有时间在走（真的 tailscaled 不会因为
// 时间流逝推状态，假组网拨时钟时会推，所以那边测不出计时器有没有登记），以及开机时早就离线的电脑不提醒。
package node

import (
	"testing"
	"time"

	onet "meridiandesk/svc/net"
	"meridiandesk/svc/peercache"
	"meridiandesk/svc/protocol/ipcpb"
)

// alertNode 是带一台“我的电脑”（办公室电脑，握手过）的 Node，订阅了后台模式事件。
func alertNode(t *testing.T, macOnline bool) (*Node, *stubNet, func(time.Duration), <-chan *ipcpb.HostEvent) {
	t.Helper()
	mac := onet.Node{ID: "n-mac", Name: "办公室电脑", UserID: "alice", Online: macOnline}
	n, clk := listNode(t, mac)
	_ = n.o.Peers.Put(peercache.Entry{NodeID: "n-mac", InstallID: "i-mac", Name: "办公室电脑", OS: "mac", LastSeen: listT0})
	_, ch := n.hostSubs.add()
	net := n.o.Net.(*stubNet)
	advance := func(d time.Duration) { clk.Set(clk.Now().Add(d)) }
	return n, net, advance, ch
}

func setMacOnline(net *stubNet, online bool) {
	net.st.Peers[0].Online = online
}

func drain(ch <-chan *ipcpb.HostEvent) []*ipcpb.Notice {
	var out []*ipcpb.Notice
	for {
		select {
		case e := <-ch:
			if x := e.GetNotice(); x != nil {
				out = append(out, x)
			}
		default:
			return out
		}
	}
}

func TestOfflineNoticeFiresFromTimerWithoutStateChange(t *testing.T) {
	n, net, advance, ch := alertNode(t, true)
	n.checkAlerts(net.State())
	setMacOnline(net, false)
	n.checkAlerts(net.State()) // 看到它离线：开始计 10 分钟
	advance(9 * time.Minute)
	if got := drain(ch); len(got) != 0 {
		t.Fatalf("没满 10 分钟不该提醒：%v", got)
	}
	advance(time.Minute) // 组网状态没再变，只靠计时器
	got := drain(ch)
	if len(got) != 1 || got[0].Kind != "offline" || got[0].Target != "n-mac" {
		t.Fatalf("满 10 分钟该由计时器提醒一次：%v", got)
	}
}

func TestOfflineAtStartupNotNotified(t *testing.T) {
	n, net, advance, ch := alertNode(t, false)
	n.checkAlerts(net.State())
	advance(time.Hour)
	n.checkAlerts(net.State())
	if got := drain(ch); len(got) != 0 {
		t.Fatalf("开机时早就离线的电脑不提醒：%v", got)
	}
}

func TestExpiryNoticeFiresFromTimerWithoutStateChange(t *testing.T) {
	n, net, advance, ch := alertNode(t, true)
	net.st.KeyExpiry = listT0.Add(20 * 24 * time.Hour)
	n.checkAlerts(net.State())
	advance(6*24*time.Hour - time.Second)
	if got := drain(ch); len(got) != 0 {
		t.Fatalf("还剩 14 天多不该提醒：%v", got)
	}
	advance(time.Second)
	got := drain(ch)
	if len(got) != 1 || got[0].Kind != "key_expiry" || got[0].Title != "本机的组网登录 14 天后过期" || got[0].Target != tailscaleMachines {
		t.Fatalf("进入 14 天时该由计时器提醒一次：%v", got)
	}
}

func TestAccountCarriesKeyExpiry(t *testing.T) {
	n, net, _, _ := alertNode(t, true)
	net.st.KeyExpiry = time.Date(2027, 1, 2, 3, 4, 5, 0, time.FixedZone("CST", 8*3600))
	if got := (&ipcServer{n: n}).account().KeyExpiry; got != "2027-01-01T19:04:05Z" {
		t.Fatalf("账号里的过期时间要是 UTC RFC 3339：%q", got)
	}
	net.st.KeyExpiry = time.Time{}
	if got := (&ipcServer{n: n}).account().KeyExpiry; got != "" {
		t.Fatalf("关了过期时为空：%q", got)
	}
}
