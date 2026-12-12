// 长时间中继换端口重新打洞的判断测试（repunch.go，R-008；2026-12-11 用户同意加）。
package node

import (
	"testing"
	"time"

	onet "meridiandesk/svc/net"
)

// 长时间中继换端口（repunch.go）：什么时候换、换几次。
func TestRelayWatchDue(t *testing.T) {
	t0 := time.Date(2026, 12, 11, 22, 0, 0, 0, time.UTC)
	self := onet.Node{ID: "self", PublicV6: true}
	desk := onet.Node{ID: "desk", Name: "DESKTOP-4L4MS43", Online: true, PublicV6: true}
	pang := onet.Node{ID: "pang", Name: "庞胖胖", Online: true, PublicV6: true}
	relay := func(at time.Time) pingResult { return pingResult{PingResult: onet.PingResult{Relay: "dfw"}, at: at} }
	direct := func(at time.Time) pingResult { return pingResult{PingResult: onet.PingResult{Direct: true}, at: at} }

	// run 每 5 秒一轮采样，desk 用 deskPing 给的结果、庞胖胖一直直连，返回第一次要换端口的时间和对象。
	run := func(w *relayWatch, self onet.Node, peers []onet.Node, from, to time.Time, deskPing func(time.Time) (pingResult, bool)) (time.Time, string) {
		for now := from; !now.After(to); now = now.Add(5 * time.Second) {
			pings := map[string]pingResult{"pang": direct(now)}
			if r, ok := deskPing(now); ok {
				pings["desk"] = r
			}
			if p, ok := w.due(now, self, peers, pings); ok {
				return now, p.Name
			}
		}
		return time.Time{}, ""
	}
	alwaysRelay := func(now time.Time) (pingResult, bool) { return relay(now), true }

	t.Run("连续中继满 3 分钟换一次，之后不再为它换", func(t *testing.T) {
		w := &relayWatch{}
		at, who := run(w, self, []onet.Node{desk, pang}, t0, t0.Add(10*time.Minute), alwaysRelay)
		if who != "DESKTOP-4L4MS43" || at.Sub(t0) != repunchAfter {
			t.Fatalf("第一次换端口：%v 为 %q，要 3 分钟时为 DESKTOP-4L4MS43", at.Sub(t0), who)
		}
		if _, who := run(w, self, []onet.Node{desk, pang}, at.Add(5*time.Second), at.Add(time.Hour), alwaysRelay); who != "" {
			t.Fatalf("换过一次还中继，又为 %q 换了", who)
		}
	})
	t.Run("直连过一次后再卡住，可以再换（隔够 10 分钟）", func(t *testing.T) {
		w := &relayWatch{}
		at, _ := run(w, self, []onet.Node{desk, pang}, t0, t0.Add(10*time.Minute), alwaysRelay)
		back := at.Add(time.Minute)
		ping := func(now time.Time) (pingResult, bool) {
			if now.Before(back) {
				return direct(now), true
			}
			return relay(now), true
		}
		again, who := run(w, self, []onet.Node{desk, pang}, at.Add(5*time.Second), at.Add(time.Hour), ping)
		if who != "DESKTOP-4L4MS43" || again.Sub(at) != repunchCooldown {
			t.Fatalf("第二次换端口：距第一次 %v 为 %q，要隔 10 分钟（冷却比 3 分钟长）", again.Sub(at), who)
		}
	})
	t.Run("中间直连一下就重新计时", func(t *testing.T) {
		blip := t0.Add(2 * time.Minute)
		ping := func(now time.Time) (pingResult, bool) {
			if now.Equal(blip) {
				return direct(now), true
			}
			return relay(now), true
		}
		at, _ := run(&relayWatch{}, self, []onet.Node{desk, pang}, t0, t0.Add(10*time.Minute), ping)
		if at.Sub(blip) != repunchAfter+5*time.Second {
			t.Fatalf("换端口在直连之后 %v，要从直连后下一轮重新数满 3 分钟", at.Sub(blip))
		}
	})
	t.Run("没有新采样不算中继", func(t *testing.T) {
		ping := func(now time.Time) (pingResult, bool) { return relay(t0), now.Equal(t0) } // 只有第一轮有结果
		if _, who := run(&relayWatch{}, self, []onet.Node{desk, pang}, t0, t0.Add(10*time.Minute), ping); who != "" {
			t.Fatalf("采样早就没了还为 %q 换端口", who)
		}
	})
	t.Run("两头有一头没有公网 IPv6 不换", func(t *testing.T) {
		noV6 := desk
		noV6.PublicV6 = false
		if _, who := run(&relayWatch{}, self, []onet.Node{noV6, pang}, t0, t0.Add(10*time.Minute), alwaysRelay); who != "" {
			t.Fatalf("对方没有公网 IPv6 还为 %q 换端口", who)
		}
		selfNoV6 := self
		selfNoV6.PublicV6 = false
		if _, who := run(&relayWatch{}, selfNoV6, []onet.Node{desk, pang}, t0, t0.Add(10*time.Minute), alwaysRelay); who != "" {
			t.Fatalf("本机没有公网 IPv6 还为 %q 换端口", who)
		}
	})
	t.Run("离线的不换", func(t *testing.T) {
		off := desk
		off.Online = false
		if _, who := run(&relayWatch{}, self, []onet.Node{off, pang}, t0, t0.Add(10*time.Minute), alwaysRelay); who != "" {
			t.Fatalf("离线的 %q 也换了端口", who)
		}
	})
}
