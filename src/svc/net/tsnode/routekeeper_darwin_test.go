// 在真的 Mac 上核对读到的路由表：IPv4 /32 网段、有没有限本网卡的 100.64/10，都和 netstat 一致。只读，不需要 root。
package tsnode

import (
	"net/netip"
	"os/exec"
	"strings"
	"testing"
)

func TestRouteTableMatchesNetstat(t *testing.T) {
	out, err := exec.Command("/usr/sbin/netstat", "-rnf", "inet").Output()
	if err != nil {
		t.Fatal(err)
	}
	dev, scoped := "lo0", false // 没装组网时拿 lo0 顶，只核对 /32
	for _, l := range strings.Split(string(out), "\n") {
		if f := strings.Fields(l); len(f) >= 4 && f[0] == "100.64/10" {
			dev = f[3]
			scoped = scoped || strings.Contains(f[2], "I")
		}
	}
	have, err := routeTable(dev)
	if err != nil {
		t.Fatal(err)
	}
	if have.scoped != scoped {
		t.Errorf("限 %s 的 100.64/10：netstat %v，我们读到 %v", dev, scoped, have.scoped)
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
		if !have.all[p] {
			t.Errorf("netstat 有 %s（%s），我们没读到", f[0], f[2])
		}
	}
	t.Logf("核对了 %d 条 /32，共读到 %d 条，限本网卡的 100.64/10=%v", n, len(have.all), have.scoped)
}
