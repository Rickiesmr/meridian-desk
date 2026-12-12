// guard 规则的单元测试（R-003、R-011、R-016）。
package guard

import (
	"errors"
	"testing"

	"meridiandesk/svc/config"
)

type fakeSys struct {
	console, filevault, power bool
	awake, stream             bool
	awakeCalls                int
	fwErr                     error
}

func (f *fakeSys) Console() Console {
	if f.console {
		return ConsoleDesktop
	}
	return ConsoleNoUser
}
func (f *fakeSys) FileVault() bool { return f.filevault }
func (f *fakeSys) OnPower() bool   { return f.power }
func (f *fakeSys) KeepAwake(on bool) error {
	f.awake = on
	f.awakeCalls++
	return nil
}
func (f *fakeSys) Edition() string { return EditionWinPro }
func (f *fakeSys) Firewall(want Firewall) (bool, error) {
	if f.fwErr != nil {
		return false, f.fwErr
	}
	_, f.stream = want.Rule(RuleStreamTCP)
	return true, nil
}
func (f *fakeSys) Changed() <-chan struct{} { return nil }

func TestPermissionsPerOS(t *testing.T) {
	mac := Permissions("mac", nil, true)
	if len(mac) != 2 || mac[0].Name != "屏幕录制" || mac[1].Name != "辅助功能" || AllGranted(mac) {
		t.Fatalf("Mac 没回报时应两项都没授权：%+v", mac)
	}
	mac = Permissions("mac", &HostPermissions{ScreenRecording: true}, false)
	if !mac[0].Granted || mac[1].Granted || AllGranted(mac) {
		t.Fatalf("只授了屏幕录制：%+v", mac)
	}
	if !AllGranted(Permissions("mac", &HostPermissions{true, true}, false)) {
		t.Fatal("Mac 两项都授了应齐全，不看防火墙")
	}
	win := Permissions("win", &HostPermissions{}, false)
	if len(win) != 1 || win[0].Name != "防火墙" || win[0].Granted {
		t.Fatalf("Win 只看防火墙：%+v", win)
	}
}

func TestWantAwakeOnlyWhenOpenAndOnPower(t *testing.T) {
	on := config.Settings{AllowControl: true, NoSleepOnPower: true}
	cases := []struct {
		s     config.Settings
		power bool
		want  bool
	}{
		{on, true, true},
		{on, false, false}, // 用电池不防睡眠
		{config.Settings{AllowControl: false, NoSleepOnPower: true}, true, false},
		{config.Settings{AllowControl: true, NoSleepOnPower: false}, true, false},
	}
	for i, c := range cases {
		if got := WantAwake(c.s, c.power); got != c.want {
			t.Errorf("第 %d 条：得到 %v", i, got)
		}
	}
}

func TestApplyFollowsSettingsAndSystem(t *testing.T) {
	sys := &fakeSys{console: true, power: true}
	g := New(sys)
	s := config.Settings{AllowControl: true, NoSleepOnPower: true}
	if err := g.Apply(s, nil); err != nil {
		t.Fatal(err)
	}
	if !sys.awake || !sys.stream || !g.Snapshot().Awake || !g.Snapshot().FirewallOK {
		t.Fatalf("开着允许被控应防睡眠、开推流端口：%+v", sys)
	}
	sys.power = false // 拔电源
	g.Apply(s, nil)
	if sys.awake || g.Snapshot().Awake {
		t.Fatal("拔了电源应放下防睡眠")
	}
	s.AllowControl = false
	g.Apply(s, nil)
	if sys.stream {
		t.Fatal("关了允许被控应撤掉推流端口规则")
	}
}

func TestFirewallErrorShowsAsNotGranted(t *testing.T) {
	sys := &fakeSys{power: true, fwErr: errors.New("第三方防火墙拦了")}
	g := New(sys)
	if err := g.Apply(config.Settings{AllowControl: true, NoSleepOnPower: true}, nil); err == nil {
		t.Fatal("防火墙出错应报出来记日志")
	}
	snap := g.Snapshot()
	if snap.FirewallOK || AllGranted(snap.Permissions("win")) || !snap.Awake {
		t.Fatalf("防火墙没建成应显示没授权、防睡眠照常：%+v", snap)
	}
}

func TestWaitingLoginOnlyOnMac(t *testing.T) {
	s := Snapshot{ConsoleUser: false}
	if !s.WaitingLogin("mac") || s.WaitingLogin("win") {
		t.Fatal("只有 Mac 没人登录时等待登录；Win 推流在登录界面也在跑")
	}
}

func TestSetHostReportsChange(t *testing.T) {
	g := New(&fakeSys{})
	if !g.SetHost(HostPermissions{}) {
		t.Fatal("第一次回报算变化")
	}
	if g.SetHost(HostPermissions{}) {
		t.Fatal("一样的回报不算变化")
	}
	if !g.SetHost(HostPermissions{ScreenRecording: true}) {
		t.Fatal("授了屏幕录制算变化")
	}
	snap := g.Snapshot()
	snap.Host.Accessibility = true
	if g.Snapshot().Host.Accessibility {
		t.Fatal("Snapshot 应返回副本")
	}
}
