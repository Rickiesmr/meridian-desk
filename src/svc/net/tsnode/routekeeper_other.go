//go:build !darwin

package tsnode

import (
	"context"

	"tailscale.com/types/logger"
	"tailscale.com/wgengine/router"
)

// keepRoutes 只有 Mac 要做：Windows 的路由按网卡分开存，官方客户端的和我们的能同时在，它退出不影响我们的。
func keepRoutes(_ context.Context, r router.Router, _ string, _ logger.Logf) router.Router { return r }
