//go:build !fakenet

package main

import (
	"context"
	"errors"
	"log/slog"

	"meridiandesk/svc/config"
)

// runTestNet 只在验收测试构建里有内容（testnet_on.go）。
func runTestNet(context.Context, string, config.Settings, *slog.Logger) (bool, error) {
	return false, nil
}

// fakeHost 只在验收测试构建里有（testnet_on.go）。
func fakeHost() error {
	return errors.New("fakehost 只在验收测试构建里有")
}
