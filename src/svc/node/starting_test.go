// 组网还在启动时账号要带 starting，主界面才不会在升级、重启后的头几秒误弹首次向导（2026-12-11 用户反馈）。
package node

import (
	"testing"

	onet "meridiandesk/svc/net"
)

func TestAccountSaysStarting(t *testing.T) {
	for name, c := range map[string]struct {
		st       onet.State
		starting bool
	}{
		"启动中": {onet.State{Starting: true}, true},
		"要登录": {onet.State{}, false},
		"已登录": {onet.State{LoggedIn: true}, false},
	} {
		s := &ipcServer{n: &Node{o: Options{Net: &stubNet{st: c.st}}}}
		if a := s.account(); a.Starting != c.starting || a.LoggedIn != c.st.LoggedIn {
			t.Errorf("%s：starting=%v logged_in=%v", name, a.Starting, a.LoggedIn)
		}
	}
}
