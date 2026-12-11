// 公网 IPv6 判断的测试（换端口重新打洞只在两头都有公网 IPv6 时做，node/repunch.go，R-008）。
package tsnode

import "testing"

// publicV6：只有公布了公网 IPv6 的电脑才值得为它换端口重新打洞（node/repunch.go）。
func TestPublicV6(t *testing.T) {
	cases := []struct {
		addrs []string
		want  bool
	}{
		{[]string{"189.203.1.2:41641", "192.168.8.155:41641"}, false},
		{[]string{"192.168.8.155:41641", "[2001:db8:1::5]:41641"}, true},
		{[]string{"[fd77:77:77::1]:41641"}, false},      // 私有（ULA）
		{[]string{"[fe80::1]:41641"}, false},            // 链路本地
		{[]string{"[::ffff:189.203.1.2]:41641"}, false}, // IPv4 映射
		{[]string{"not an address"}, false},
		{nil, false},
	}
	for _, c := range cases {
		if got := publicV6(c.addrs); got != c.want {
			t.Errorf("publicV6(%v) = %v，要 %v", c.addrs, got, c.want)
		}
	}
}
