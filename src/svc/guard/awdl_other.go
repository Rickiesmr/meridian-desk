//go:build !darwin

package guard

import "log/slog"

// NewAirDropPause：只有 Mac 有隔空投送接口，别的系统返回 nil（组网服务据此不起那个协程）。
func NewAirDropPause(*slog.Logger) func(on bool) error { return nil }
