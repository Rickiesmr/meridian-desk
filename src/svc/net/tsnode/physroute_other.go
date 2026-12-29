//go:build !darwin

package tsnode

import (
	"context"

	"tailscale.com/net/netmon"
	"tailscale.com/types/logger"
)

// followPhysical 只有 Mac 要做：Windows 用单地址路由绕（vpnbypass.go），见 physroute.go。
func followPhysical(context.Context, *netmon.Monitor, logger.Logf) {}
