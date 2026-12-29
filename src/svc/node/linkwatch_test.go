// 「正在建立直连」的判断测试（linkwatch.go，R-008；用户 2026-12-29）。
package node

import (
	"testing"
	"time"

	onet "meridiandesk/svc/net"
)

func TestSettlingWhileFindingDirectPath(t *testing.T) {
	desk := onet.Node{ID: "n-desk", Name: "公司电脑", UserID: "alice", Online: true, Relay: "tok"}
	n, clk := listNode(t, desk)
	n.addLive(desk, "i-desk")
	net := n.o.Net.(*stubNet)
	link := func() (string, bool) {
		l := n.deviceList().Devices[1].Link
		return l.Kind, l.Settling
	}
	want := func(what, kind string, settling bool) {
		t.Helper()
		if k, s := link(); k != kind || s != settling {
			t.Fatalf("%s：得到 %s settling=%v，要 %s settling=%v", what, k, s, kind, settling)
		}
	}
	want("刚上线", "relay", true)
	clk.Set(clk.Now().Add(29 * time.Second))
	want("29 秒还没通", "relay", true)
	clk.Set(clk.Now().Add(time.Second))
	want("满 30 秒就如实写中继", "relay", false)
	net.st.Peers[0].Direct = true
	want("通了", "direct", false)
	clk.Set(clk.Now().Add(time.Hour))
	net.st.Peers[0].Direct = false
	want("对方重启，从直连掉下来", "relay", true)
	clk.Set(clk.Now().Add(time.Minute))
	want("一直没恢复", "relay", false)

	// 离线再上线从头算
	p := n.peers["n-desk"]
	delete(n.peers, "n-desk")
	n.deviceList()
	n.peers["n-desk"] = p
	want("重新上线", "relay", true)
}
