// 在真的 Mac 上核对读到的路由表：和 netstat 列的 IPv4 /32 网段一致。只读，不需要 root。
package tsnode

import (
	"net/netip"
	"os/exec"
	"strings"
	"testing"
)

func TestRouteTableMatchesNetstat(t *testing.T) {
	have, err := routeTable()
	if err != nil {
		t.Fatal(err)
	}
	if !have[netip.MustParsePrefix("0.0.0.0/0")] && !have[netip.MustParsePrefix("::/0")] {
		t.Skip("这台 Mac 没联网")
	}
	out, err := exec.Command("/usr/sbin/netstat", "-rnf", "inet").Output()
	if err != nil {
		t.Fatal(err)
	}
	n := 0
	for _, l := range strings.Split(string(out), "\n") {
		f := strings.Fields(l)
		if len(f) < 4 || !strings.HasSuffix(f[0], "/32") || strings.ContainsAny(f[2], "IWH") {
			continue
		}
		p, err := netip.ParsePrefix(f[0])
		if err != nil {
			continue
		}
		n++
		if !have[p] {
			t.Errorf("netstat 有 %s（%s），我们没读到", f[0], f[2])
		}
	}
	t.Logf("核对了 %d 条 /32，共读到 %d 条", n, len(have))
}
