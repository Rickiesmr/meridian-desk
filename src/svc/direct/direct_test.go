// direct 包的单元测试：连接码往返和拒收、PIN 锁定和过期、哪些地址算公网可用（R-036）。
package direct

import (
	"net/netip"
	"strings"
	"testing"
	"time"
)

func TestCodeRoundTrip(t *testing.T) {
	c := Code{Addr: netip.MustParseAddr("2001:db8:abcd:1234::5"), Port: Port}
	for i := range c.FP {
		c.FP[i] = byte(i * 7)
	}
	s := c.String()
	if !strings.HasPrefix(s, "MD1-") || len(s) != 4+55+10 {
		t.Fatalf("格式不对：%s（%d）", s, len(s))
	}
	// 聊天软件转过来：小写、多了空格、横线丢了
	got, err := Parse(" " + strings.ToLower(strings.ReplaceAll(s, "-", " ")) + "\n")
	if err != nil || got != c {
		t.Fatalf("解回来不一样：%v %v", got, err)
	}
}

func TestParseRejects(t *testing.T) {
	ok := Code{Addr: netip.MustParseAddr("240e::1"), Port: Port}.String()
	for _, s := range []string{"", "MD1-HELLO", "XX1" + ok[3:], ok[:len(ok)-2],
		Code{Addr: netip.MustParseAddr("fe80::1"), Port: Port}.String(),        // 链路本地
		Code{Addr: netip.MustParseAddr("::ffff:1.2.3.4"), Port: Port}.String(), // IPv4 映射
		Code{Addr: netip.MustParseAddr("240e::1"), Port: 0}.String()} {
		if _, err := Parse(s); err == nil {
			t.Errorf("该解不开：%q", s)
		}
	}
}

func TestGuardLocksAfterFiveWrong(t *testing.T) {
	g := NewGuard()
	pin, now := g.PIN(), time.Unix(1000, 0)
	wrong := "x" + pin[1:]
	for i := 0; i < MaxWrong-1; i++ {
		if c := g.Check(wrong, now); c != "DIRECT_PIN_WRONG" {
			t.Fatalf("第 %d 次：%s", i+1, c)
		}
	}
	if c := g.Check(wrong, now); c != "PIN_LOCKED" {
		t.Fatalf("第 5 次该锁：%s", c)
	}
	if g.PIN() == pin {
		t.Fatal("锁上时该换 PIN")
	}
	if c := g.Check(g.PIN(), now.Add(LockFor-time.Second)); c != "PIN_LOCKED" {
		t.Fatalf("锁着时对的也不放：%s", c)
	}
	if c := g.Check(g.PIN(), now.Add(LockFor)); c != "" {
		t.Fatalf("锁过了该放：%s", c)
	}
}

func TestGuardOldMistakesExpire(t *testing.T) {
	g := NewGuard()
	now := time.Unix(1000, 0)
	for i := 0; i < MaxWrong-1; i++ {
		g.Check("bad", now)
	}
	if c := g.Check("bad", now.Add(Window)); c != "DIRECT_PIN_WRONG" {
		t.Fatalf("10 分钟前错的不算：%s", c)
	}
}

func TestUsable(t *testing.T) {
	for s, want := range map[string]bool{"2001:db8:5::1": true, "2001:0:1::1": false, "2002:c000:204::1": false,
		"fd7a:115c:a1e0::1": false, "fe80::1": false, "::1": false} {
		if Usable(netip.MustParseAddr(s)) != want {
			t.Errorf("%s 该是 %v", s, want)
		}
	}
}
