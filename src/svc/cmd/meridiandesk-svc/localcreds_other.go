//go:build !windows && !darwin

package main

import (
	"log/slog"

	"google.golang.org/grpc/credentials"
)

// localCreds：只有 Win、Mac 版（D-S2）。其他平台不取对端身份，node 因此不认任何后台模式（宁可拒绝）。
func localCreds() credentials.TransportCredentials { return nil }

// agentLauncher：其他平台不拉后台模式。
func agentLauncher(*slog.Logger) func() { return nil }

// uiLauncher：其他平台不开主界面。
func uiLauncher(*slog.Logger) func() { return nil }
