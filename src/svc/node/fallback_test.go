// 兜底远程桌面矩阵的单元测试（R-010 补充说明的表）。
package node

import (
	"testing"

	"meridiandesk/svc/guard"
	"meridiandesk/svc/protocol/peerpb"
)

func TestFallbackMatrix(t *testing.T) {
	const addr = "100.64.0.7"
	cases := []struct {
		ctl, edition string
		on           bool
		want         peerpb.FallbackKind
	}{
		{"mac", guard.EditionMac, true, peerpb.FallbackKind_FALLBACK_KIND_MAC_SCREEN_SHARING},
		{"win", guard.EditionMac, true, peerpb.FallbackKind_FALLBACK_KIND_BUILTIN_VNC},
		{"win", guard.EditionWinPro, true, peerpb.FallbackKind_FALLBACK_KIND_MSTSC},
		{"mac", guard.EditionWinPro, true, peerpb.FallbackKind_FALLBACK_KIND_NEED_WINDOWS_APP},
		{"mac", guard.EditionWinHome, true, peerpb.FallbackKind_FALLBACK_KIND_UNSUPPORTED},
		{"win", guard.EditionWinHome, false, peerpb.FallbackKind_FALLBACK_KIND_UNSUPPORTED}, // 不支持先于未开启
		{"win", guard.EditionWinPro, false, peerpb.FallbackKind_FALLBACK_KIND_OFF},
	}
	for _, c := range cases {
		r := fallbackPlan(c.ctl, c.edition, c.on, addr)
		if r.Kind != c.want {
			t.Errorf("%s 控制 %s（开=%v）：得到 %v，应为 %v", c.ctl, c.edition, c.on, r.Kind, c.want)
		}
		connectable := c.want != peerpb.FallbackKind_FALLBACK_KIND_UNSUPPORTED && c.want != peerpb.FallbackKind_FALLBACK_KIND_OFF
		if connectable != (r.Address == addr) {
			t.Errorf("%v：能连时才给组网地址，得到 %q", c.want, r.Address)
		}
	}
	if r := fallbackPlan("mac", guard.EditionWinPro, true, addr); r.InstallUrl != WindowsAppURL {
		t.Errorf("Mac 控制 Win 专业版要给 Windows App 下载链接，得到 %q", r.InstallUrl)
	}
}
