// 重启后沿用组网登录（keepLogin，2026-12-11 远程重启后要重新登录的修复）。
package tsnode

import (
	"testing"

	"tailscale.com/ipn"
	"tailscale.com/ipn/store/mem"
)

// fakeLogin 模拟 LocalBackend 的账号部分：current 为空表示启动时落在没存过的空账号上。
type fakeLogin struct {
	profiles []ipn.LoginProfileView
	current  ipn.LoginProfileView
	prefs    ipn.Prefs
	edits    int
}

func (f *fakeLogin) CurrentProfile() ipn.LoginProfileView { return f.current }
func (f *fakeLogin) ListProfiles() []ipn.LoginProfileView { return f.profiles }
func (f *fakeLogin) Prefs() ipn.PrefsView                 { return f.prefs.View() }
func (f *fakeLogin) SwitchProfile(id ipn.ProfileID) error {
	for _, p := range f.profiles {
		if p.ID() == id {
			f.current = p
		}
	}
	return nil
}
func (f *fakeLogin) EditPrefs(mp *ipn.MaskedPrefs) (ipn.PrefsView, error) {
	f.edits++
	if mp.ForceDaemonSet {
		f.prefs.ForceDaemon = mp.ForceDaemon
	}
	return f.prefs.View(), nil
}

func profile(id, key string) ipn.LoginProfileView {
	return (&ipn.LoginProfile{ID: ipn.ProfileID(id), Key: ipn.StateKey(key)}).View()
}

func TestKeepLoginRestoresLastProfile(t *testing.T) {
	st := new(mem.Store)
	_ = st.WriteState(ipn.CurrentProfileStateKey, []byte("profile-b"))
	f := &fakeLogin{profiles: []ipn.LoginProfileView{profile("a", "profile-a"), profile("b", "profile-b")},
		current: (&ipn.LoginProfile{}).View()}
	keepLogin(f, st, t.Logf)
	if f.current.ID() != "b" {
		t.Fatalf("切到了 %q，要的是上次用的 b", f.current.ID())
	}
	if !f.prefs.ForceDaemon {
		t.Fatal("没打开无人值守，下次重启还会丢登录")
	}
}

func TestKeepLoginNeverLoggedIn(t *testing.T) {
	f := &fakeLogin{current: (&ipn.LoginProfile{}).View()}
	keepLogin(f, new(mem.Store), t.Logf)
	if f.current.Key() != "" || f.edits != 0 {
		t.Fatal("从没登录过时不该切账号、改设置")
	}
}

func TestKeepLoginAlreadyUnattended(t *testing.T) {
	f := &fakeLogin{current: profile("a", "profile-a"), prefs: ipn.Prefs{ForceDaemon: true}}
	keepLogin(f, new(mem.Store), t.Logf)
	if f.edits != 0 {
		t.Fatal("已经是无人值守时不该再存一次设置")
	}
}
