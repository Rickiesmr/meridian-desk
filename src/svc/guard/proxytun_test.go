// R-030：代理软件虚拟网卡按名字认（验收 T-R030-1 走整条链路，这里补边界）。
package guard

import "testing"

func TestMatchProxyTun(t *testing.T) {
	cases := map[string]string{
		"Mihomo": "Mihomo", "META": "META", "clash-tun": "clash-tun", "HiddifyTunnel": "HiddifyTunnel",
		"Metadata Adapter": "", "Clashy": "", "以太网": "", "utun3": "", "Tailscale": "", "": "",
	}
	for name, want := range cases {
		if got := MatchProxyTun([]string{"WLAN", name}); got != want {
			t.Errorf("MatchProxyTun(%q) = %q，应为 %q", name, got, want)
		}
	}
}
