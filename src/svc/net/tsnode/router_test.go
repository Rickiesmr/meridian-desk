//go:build windows || darwin

// 验证 R-002 的发布构建能够选到平台路由实现，不需要实际创建系统网卡。
package tsnode

import (
	"testing"

	"tailscale.com/wgengine/router"
)

func TestPlatformRouterRegistered(t *testing.T) {
	if _, ok := router.HookNewUserspaceRouter.GetOk(); !ok {
		t.Fatal("系统网卡模式需要平台注册路由实现")
	}
}
