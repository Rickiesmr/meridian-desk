//go:build windows

// T-R501-3：在本机只读地查“忽略默认路由”的网卡和网关，不加不删任何路由。
// 只有开着全隧道 VPN 的电脑才有结论（用户的 Rickie），其余电脑上只验证读得出来、不报错。
package vpnbypass

import "testing"

func TestSystemGatewaysReadOnly(t *testing.T) {
	v4, v6, err := System{}.Gateways()
	if err != nil {
		t.Fatalf("读网关出错：%v", err)
	}
	t.Logf("IPv4 绕行网关：%v；IPv6 绕行网关：%v", v4 != nil, v6 != nil) // 不打印地址
	for _, g := range []*Gateway{v4, v6} {
		if g != nil && (g.If == 0 || !g.NextHop.IsValid()) {
			t.Fatalf("网关不完整：%+v", g)
		}
	}
}
