// 防火墙规则的单元测试（design.md「安全」、单向门 U-5；R-005 安全基线、R-010）。
package guard

import (
	"slices"
	"testing"

	"meridiandesk/svc/config"
)

func TestFirewallPeerAlwaysStreamOnlyWhenAllowed(t *testing.T) {
	f := FirewallFor(EditionWinPro, config.Settings{}, nil)
	if _, ok := f.Rule(RulePeer); !ok {
		t.Fatal("设备间协议端口任何时候都要放行组网地址")
	}
	if _, ok := f.Rule(RuleStreamTCP); ok {
		t.Fatal("没开允许被控不该放行推流端口")
	}
	f = FirewallFor(EditionWinPro, config.Settings{AllowControl: true}, nil)
	for _, name := range []string{RulePeer, RuleStreamTCP, RuleStreamUDP} {
		r, ok := f.Rule(name)
		if !ok || !slices.Equal(r.From, []string{TailnetRange}) {
			t.Fatalf("%s 应只放行组网网段，得到 %+v", name, r)
		}
	}
}

func TestFallbackOnlyFromOwnPeers(t *testing.T) {
	s := config.Settings{FallbackDesktop: true}
	f := FirewallFor(EditionWinPro, s, []string{"100.64.0.9", "100.64.0.3", "100.64.0.9"})
	r, ok := f.Rule(RuleFallbackTCP)
	if !ok || !f.FallbackService {
		t.Fatalf("开了兜底应有规则并开系统远程桌面，得到 %+v", f)
	}
	if !slices.Equal(r.Ports, []int{3389}) || !slices.Equal(r.From, []string{"100.64.0.3", "100.64.0.9"}) {
		t.Fatalf("Win 兜底只放行本人其他电脑的 3389（排好序、去重），得到 %+v", r)
	}
	if r, _ := FirewallFor(EditionMac, s, []string{"100.64.0.3"}).Rule(RuleFallbackTCP); !slices.Equal(r.Ports, []int{5900}) {
		t.Fatalf("Mac 兜底是 5900，得到 %+v", r)
	}
	// 没有本人其他电脑时不建规则（谁都不放行），但系统服务照开：本人下一台电脑上线时规则随组网状态补上
	f = FirewallFor(EditionWinPro, s, nil)
	if _, ok := f.Rule(RuleFallbackTCP); ok || !f.FallbackService {
		t.Fatalf("没有本人其他电脑：不该有规则、系统服务照开，得到 %+v", f)
	}
}

func TestFallbackNotOnWindowsHome(t *testing.T) {
	f := FirewallFor(EditionWinHome, config.Settings{FallbackDesktop: true}, []string{"100.64.0.3"})
	if _, ok := f.Rule(RuleFallbackTCP); ok || f.FallbackService {
		t.Fatalf("Win 家庭版没有远程桌面服务，不该开兜底，得到 %+v", f)
	}
}

func TestFirewallEqualIgnoresPeerOrder(t *testing.T) {
	s := config.Settings{AllowControl: true, FallbackDesktop: true}
	a := FirewallFor(EditionWinPro, s, []string{"100.64.0.3", "100.64.0.9"})
	b := FirewallFor(EditionWinPro, s, []string{"100.64.0.9", "100.64.0.3"})
	if !a.Equal(b) {
		t.Fatal("本人其他电脑的先后变了不该算规则变了")
	}
	if a.Equal(FirewallFor(EditionWinPro, s, []string{"100.64.0.3"})) {
		t.Fatal("少了一台电脑应算规则变了")
	}
}

func TestPFRulesPassOwnThenBlock(t *testing.T) {
	s := config.Settings{FallbackDesktop: true}
	got := PFRules(FirewallFor(EditionMac, s, []string{"100.64.0.9", "100.64.0.3"}))
	want := "pass in quick proto tcp from { 100.64.0.3, 100.64.0.9 } to any port 5900\nblock in quick on ! lo0 proto tcp to any port 5900\n"
	if got != want {
		t.Fatalf("先放行本人其他电脑、再挡掉其余，得到\n%s", got)
	}
	if got := PFRules(FirewallFor(EditionMac, s, nil)); got != "block in quick on ! lo0 proto tcp to any port 5900\n" {
		t.Fatalf("没有本人其他电脑时只挡，得到\n%s", got)
	}
	if PFRules(FirewallFor(EditionMac, config.Settings{}, []string{"100.64.0.3"})) != "" {
		t.Fatal("没开兜底时锚点应清空")
	}
}

// T-R402-3：旧版本的规则名和现在的一一对应，前缀换成 onedesk-。
func TestLegacyRules(t *testing.T) {
	got := LegacyRules([]string{RulePeer, RuleDirectStreamUDP})
	if len(got) != 2 || got[0] != "onedesk-peer-tcp" || got[1] != "onedesk-direct-stream-udp" {
		t.Fatalf("got %v", got)
	}
}
