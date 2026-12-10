//go:build windows

// 回归测试（2026-12-11）：组网网卡不能用官方 Tailscale 的编号，否则装着官方客户端的电脑上服务起不来。
package tsnode

import (
	"strings"
	"testing"

	"github.com/tailscale/wireguard-go/tun"
	"tailscale.com/tsconst"
)

func TestWintunGUIDNotOfficial(t *testing.T) {
	g := tun.WintunStaticRequestedGUID
	if g == nil {
		t.Fatal("要有固定编号，否则每次启动都会多出一个网络")
	}
	if strings.EqualFold(g.String(), tsconst.WintunInterfaceGUID) {
		t.Fatalf("网卡编号 %s 和官方 Tailscale 相同，装着官方客户端时建网卡会失败", g)
	}
	if !strings.EqualFold(g.String(), wintunGUID) {
		t.Fatalf("网卡编号是 %s，应为 %s", g, wintunGUID)
	}
	if tun.WintunTunnelType != "Tailscale" {
		t.Fatalf("网卡类型 %q：netmon 靠 “Tailscale Tunnel” 认出组网网卡，不能改", tun.WintunTunnelType)
	}
}
