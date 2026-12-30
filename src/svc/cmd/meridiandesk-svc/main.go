// meridiandesk-svc 是一体远控的系统服务入口：组网 + 守护 + 设备间协议（ADR 0001 D-S2-3）。
// 开机自启（R-011）：Win 是自动启动的系统服务（由服务控制管理器拉起时走 runAsService），Mac 是 LaunchDaemon；
// `meridiandesk-svc install` 注册它们（安装包在 K-12 调同一个命令），`uninstall` 撤掉。组网服务守护推流进程（K-07，host_*.go）。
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
	"time"

	"meridiandesk/svc/config"
	"meridiandesk/svc/logx"
)

// 下面几个由构建脚本 tools/build/stamp.py 用 -ldflags 写入（K-12）：
//   - version、commit：“关于”页显示，按 README 从源码编出来的要和发布包一致（R-015）；
//   - sourceURL：“关于”页的源码地址；
//   - releaseKey：发布证书公钥（PKIX DER 的 base64，来自 packaging/release-key.pub）；
//   - updateToken：私有发布仓库的只读令牌（环境变量 MERIDIANDESK_UPDATE_TOKEN，R-028）。
//     两者有一个为空的构建（开发构建、没给令牌的构建）不检查更新（update.ErrDisabled）。
//
// updateURL 是私有发布仓库“最新发布”的 GitHub API 地址（R-028：仓库不公开，只让软件经 API 读，update/github.go）。
var (
	version     = "0.0.0-dev"
	commit      = "unknown"
	sourceURL   = "https://github.com/Rickiesmr/meridian-desk"
	updateURL   = "https://api.github.com/repos/Rickiesmr/meridian-desk-releases/releases/latest"
	releaseKey  = ""
	updateToken = ""
)

// dataDir 返回服务的数据目录（docs/standards/database.md「存放位置」）和迁移说明（没迁移时为空）。
// 0.1.34 起目录名从内部代号 onedesk 改成产品名（specs/004 R-402、R-403）：升级上来时把旧目录整个搬过来，
// 设置、组网身份、配对和连接记录跟着走，用户不用重新登录。
func dataDir() (dir, note string) {
	if d := os.Getenv("MERIDIANDESK_DATA_DIR"); d != "" { // 测试和开发时改到临时目录
		return d, ""
	}
	base := "/Library/Application Support"
	if runtime.GOOS == "windows" {
		base = os.Getenv("ProgramData")
	}
	return migrateDir(filepath.Join(base, legacyDataName), filepath.Join(base, "Meridian Desk"))
}

// legacyDataName 是 0.1.33 及以前的数据目录名，只用来迁移。
const legacyDataName = "onedesk"

// migrateDir 在新目录还没有、旧目录在时把旧目录改名成新目录。新目录已经在（迁过了，或新装）就不碰旧目录。
// 改名失败（比如旧目录里还有文件开着）这次先用旧目录、下次启动再迁：宁可晚迁，不能拿空目录启动把身份和配对弄丢。
func migrateDir(old, cur string) (dir, note string) {
	if _, err := os.Stat(cur); err == nil {
		return cur, ""
	}
	if _, err := os.Stat(old); err != nil {
		return cur, ""
	}
	if err := os.Rename(old, cur); err != nil {
		return old, "数据目录这次没搬成，先用旧目录：" + err.Error()
	}
	return cur, "数据目录已从 " + old + " 搬到 " + cur
}

func main() {
	showVersion := flag.Bool("version", false, "打印版本后退出")
	flag.Parse()
	if *showVersion {
		fmt.Printf("meridiandesk-svc %s (%s)\n", version, commit)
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
	dir, moved := dataDir()
	w, err := logx.OpenRotating(filepath.Join(dir, "logs", "svc.log"), logx.MaxSize)
	if err != nil {
		return err
	}
	defer w.Close()
	log := logx.New(w)
	if moved != "" {
		log.Info(moved)
	}
	if n := config.RemoveLeftovers(dir, time.Now()); n > 0 {
		log.Info("清掉上次没写完的临时文件", "files", n)
	}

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
	go watchAppRemoved(ctx, log) // Mac：App 被拖进废纸篓就卸掉自己（appwatch_darwin.go）
	err = runReal(ctx, dir, settings, log)
	log.Info("服务退出", "err", err)
	return err
}
