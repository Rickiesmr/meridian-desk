// onedesk-svc 是一体远控的系统服务入口：组网 + 守护 + 设备间协议（ADR 0001 D-S2-3）。
// 骨架阶段只做：打开日志、读配置、等退出信号；注册 Windows 服务 / LaunchDaemon、启动内嵌 tailscaled、拉起推流进程在后续切片里接上。
package main

import (
	"context"
	"errors"
	"flag"
	"fmt"
	"os"
	"os/signal"
	"path/filepath"
	"runtime"
	"syscall"

	"onedesk/svc/config"
	"onedesk/svc/logx"
)

// version 和 commit 由构建脚本用 -ldflags 写入，“关于”页显示，满足 R-015 可复现核对。
var (
	version = "0.0.0-dev"
	commit  = "unknown"
)

// dataDir 返回服务的数据目录（docs/standards/database.md「存放位置」）。
func dataDir() string {
	if d := os.Getenv("ONEDESK_DATA_DIR"); d != "" { // 测试和开发时改到临时目录
		return d
	}
	if runtime.GOOS == "windows" {
		return filepath.Join(os.Getenv("ProgramData"), "onedesk")
	}
	return "/Library/Application Support/onedesk"
}

func main() {
	showVersion := flag.Bool("version", false, "打印版本后退出")
	flag.Parse()
	if *showVersion {
		fmt.Printf("onedesk-svc %s (%s)\n", version, commit)
		return
	}
	if err := run(); err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

func run() error {
	dir := dataDir()
	w, err := logx.OpenRotating(filepath.Join(dir, "logs", "svc.log"), logx.MaxSize)
	if err != nil {
		return err
	}
	defer w.Close()
	log := logx.New(w)

	settings, err := config.Load(filepath.Join(dir, "settings.json"))
	if err != nil && !errors.Is(err, config.ErrNewerVersion) {
		return err
	}
	log.Info("服务启动", "version", version, "commit", commit,
		"allow_control", settings.AllowControl, "settings_read_only", err != nil)

	ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer stop()
	// 验收测试构建（build tag fakenet）在这里接上假组网跑完整的组网服务；发布构建里 runTestNet 什么都不做
	if handled, err := runTestNet(ctx, dir, settings, log); handled {
		return err
	}
	err = runReal(ctx, dir, settings, log)
	log.Info("服务退出", "err", err)
	return err
}
