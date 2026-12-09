// onedesk-svc 是一体远控的系统服务入口：组网 + 守护 + 设备间协议（ADR 0001 D-S2-3）。
// 开机自启（R-011）：Win 是自动启动的系统服务（由服务控制管理器拉起时走 runAsService），Mac 是 LaunchDaemon；
// `onedesk-svc install` 注册它们（安装包在 K-12 调同一个命令），`uninstall` 撤掉。组网服务守护推流进程（K-07，host_*.go）。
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
	var err error
	switch flag.Arg(0) {
	case "install":
		err = install(flag.Args()[1:])
	case "uninstall":
		err = uninstall()
	case "fakehost": // 只有验收测试构建有：守护拉起的占位推流进程（testnet_on.go）
		err = fakeHost()
	case "":
		var handled bool
		if handled, err = runAsService(run); !handled {
			ctx, stop := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
			err = run(ctx)
			stop()
		}
	default:
		err = fmt.Errorf("不认识的子命令 %q（可用：install、uninstall）", flag.Arg(0))
	}
	if err != nil {
		fmt.Fprintln(os.Stderr, err)
		os.Exit(1)
	}
}

// run 跑组网服务直到 ctx 结束（收到退出信号，或服务控制管理器要求停止）。
func run(ctx context.Context) error {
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

	// 验收测试构建（build tag fakenet）在这里接上假组网跑完整的组网服务；发布构建里 runTestNet 什么都不做
	if handled, err := runTestNet(ctx, dir, settings, log); handled {
		return err
	}
	err = runReal(ctx, dir, settings, log)
	log.Info("服务退出", "err", err)
	return err
}
