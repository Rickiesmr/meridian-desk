//go:build !darwin

// 拖进废纸篓即卸载只在 Mac 上有（appwatch_darwin.go）；Windows 走系统的「卸载程序」（安装包 MSI）。
package main

import (
	"context"
	"log/slog"
)

func watchAppRemoved(context.Context, *slog.Logger) {}
