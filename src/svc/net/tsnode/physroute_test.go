// specs/005 的 T-R506-1～4：开着全隧道 VPN 时组网绑哪块网卡（physroute.go）。
package tsnode

import (
	"testing"
	"time"
)

var (
	wifi  = physIface{name: "en0", index: 15, v4: true, v6: true}
	cable = physIface{name: "en7", index: 9, v4: true}
)

type physCase struct {
	t     *testing.T
	p     *physPicker
	now   time.Time
	up    bool
	tries int
}

func newPhysCase(t *testing.T) *physCase {
	c := &physCase{t: t, now: time.Unix(1000, 0), up: true}
	c.p = &physPicker{reach: func(physIface) bool { c.tries++; return c.up }}
	return c
}

func (c *physCase) want(what, def string, tunnel bool, want string, phys ...physIface) {
	c.t.Helper()
	if got := c.p.pick(def, tunnel, phys, c.now); got != want {
		c.t.Fatalf("%s：选了 %q，要 %q", what, got, want)
	}
}

// T-R506-1：没开 VPN 不插手；开了选物理网卡；断开后跟着系统走。
func TestPhysFollowsVPN(t *testing.T) {
	c := newPhysCase(t)
	c.want("没开 VPN", "en0", false, "", wifi)
	c.want("VPN 接管了默认路由", "ipsec0", true, "en0", wifi)
	c.want("VPN 只写了不带网关的默认路由，认不出是哪块", "", true, "en0", wifi)
	c.want("断开 VPN 又插了网线", "en7", false, "en7", wifi, cable)
	c.want("断网", "", false, "en7")
	if c.tries != 1 {
		t.Fatalf("试了 %d 次，要 1 次", c.tries)
	}
}

// T-R506-2：Wi-Fi 直接出不去、只有 VPN 能上网：不换过去；用着的时候坏了，连续两次不通才退回 VPN；好了再回来。
func TestPhysFallsBackToVPN(t *testing.T) {
	c := newPhysCase(t)
	c.up = false
	c.want("一开始就不通", "ipsec0", true, "", wifi)
	c.up = true
	c.want("还没到再试的时候", "ipsec0", true, "", wifi)
	c.now = c.now.Add(physRecheck)
	c.want("通了", "ipsec0", true, "en0", wifi)
	c.up = false
	c.now = c.now.Add(physRecheck)
	c.want("一次没通不换", "ipsec0", true, "en0", wifi)
	c.now = c.now.Add(physRecheck)
	c.want("两次没通退回 VPN", "ipsec0", true, "ipsec0", wifi)
	c.up = true
	c.now = c.now.Add(physRecheck)
	c.want("又通了", "ipsec0", true, "en0", wifi)
}

// T-R506-3：几块物理网卡：两个地址族都有的优先；用着的还在就不换；它没了马上换。
func TestPhysChoosesInterface(t *testing.T) {
	c := newPhysCase(t)
	c.want("Wi-Fi 两个地址族都有", "utun9", true, "en0", cable, wifi)
	better := cable
	better.v6 = true
	c.want("用着的还在", "utun9", true, "en0", better, wifi)
	c.want("Wi-Fi 关了", "utun9", true, "en7", better)
	c.want("都没了，跟着系统", "utun9", true, "utun9")
}
