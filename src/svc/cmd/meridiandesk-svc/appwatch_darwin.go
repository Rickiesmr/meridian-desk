// Mac：把 Meridian Desk 拖进废纸篓就是卸载（需求 003；2026-12-14 用户：“支持应用程序拉到垃圾站直接停止服务直接卸载”）。
// Mac 上没有“卸载程序”的习惯，用户删 App 就是把它拖进废纸篓；可组网服务（LaunchDaemon）、推流和后台模式（LaunchAgent）
// 的登记在 /Library 里，App 删了它们还在：服务接着跑、每次登录还去拉已经不在的程序。所以组网服务自己盯着：
// 自己的程序文件不在原处了（被移进废纸篓或删掉），就撤掉三个登记、忘掉安装记录、停掉推流和后台模式，最后让 launchd 卸下自己。
// 数据目录（/Library/Application Support/Meridian Desk：组网身份、设置、配对、日志）留着，和 Windows 卸载一样，
// 重新装回来不用重新登录；要彻底清掉的话删这个文件夹（docs/system/runbook.md）。
//
// 访达不让把开着的 App 拖进废纸篓（“因为它已打开”），所以要先在菜单栏点「退出」：后台模式正常退出后 launchd 不再拉它
// （service_darwin.go keepUnlessQuit），组网服务随后停掉推流进程（node.Options.HostFollowsAgent），App 就没有在跑的进程了。
package main

import (
	"log/slog"
	"os"
	"os/exec"
	"strconv"
	"strings"
	"syscall"
	"time"

	"context"
)

const (
	appWatchEvery = 3 * time.Second
	pkgReceiptID  = "com.onedesk.meridian.pkg" // packaging/mac/distribution.xml 的 pkg-ref id
)

// watchAppRemoved 每 3 秒看一次自己的程序文件还在不在；连续两次不在、且没有安装器在跑（升级时安装器会先换掉整个 App），
// 就按“用户把 App 拖进了废纸篓”卸掉自己。只管装在「应用程序」里的正式安装，开发时从编译目录跑的不管。
func watchAppRemoved(ctx context.Context, log *slog.Logger) {
	exe, err := os.Executable()
	if err != nil || !strings.HasPrefix(exe, "/Applications/") {
		return
	}
	missing := 0
	t := time.NewTicker(appWatchEvery)
	defer t.Stop()
	for {
		select {
		case <-ctx.Done():
			return
		case <-t.C:
		}
		if _, err := os.Stat(exe); err == nil || !os.IsNotExist(err) || installerRunning() {
			missing = 0
			continue
		}
		if missing++; missing < 2 {
			continue
		}
		removeSelf(log)
		return
	}
}

// installerRunning：系统安装器（双击 .pkg 的「安装器」或软件内更新调的 /usr/sbin/installer）正在跑。
// 覆盖安装时安装前脚本会先卸下组网服务，正常走不到这里；这是万一卸下得晚、正赶上换 App 的那一下，别把升级当成卸载。
func installerRunning() bool {
	for _, name := range []string{"installer", "Installer"} {
		if exec.Command("/usr/bin/pgrep", "-x", name).Run() == nil {
			return true
		}
	}
	return false
}

// removeSelf 撤掉自启登记、停掉推流和后台模式、忘掉安装记录，最后卸下组网服务自己（launchd 结束本进程）。每步出错都只记日志接着做。
func removeSelf(log *slog.Logger) {
	log.Info("程序已不在「应用程序」里（拖进了废纸篓），卸掉自启登记、停掉服务；数据目录留着")
	if uid, ok := consoleUID(); ok {
		for _, label := range []string{agentLabel, hostLabel} {
			if err := launchctl("bootout", "gui/"+strconv.Itoa(uid)+"/"+label); err != nil {
				log.Info("卸下用户登录项（可能本来就没在跑）", "label", label, "err", err)
			}
		}
	}
	for _, p := range []string{agentPlist, hostPlist, daemonPlist} {
		if err := os.Remove(p); err != nil && !os.IsNotExist(err) {
			log.Warn("删不掉自启登记", "path", p, "err", err)
		}
	}
	if out, err := exec.Command("/usr/sbin/pkgutil", "--forget", pkgReceiptID).CombinedOutput(); err != nil {
		log.Info("安装记录没删成（可能本来就没有）", "err", err, "out", strings.TrimSpace(string(out)))
	}
	log.Info("卸载完成，组网服务退出")
	// 登记文件已删，launchd 卸下后不会再拉起；bootout 会结束本进程，后面不再执行
	if err := launchctl("bootout", "system/"+daemonLabel); err != nil {
		log.Warn("卸下组网服务没成功，直接退出（开机时登记已不在，不会再起来）", "err", err)
		os.Exit(0)
	}
}

// consoleUID 返回当前坐在屏幕前登录的用户（/dev/console 的属主）；登录窗口时是 root，返回 false。
func consoleUID() (int, bool) {
	fi, err := os.Stat("/dev/console")
	if err != nil {
		return 0, false
	}
	st, ok := fi.Sys().(*syscall.Stat_t)
	if !ok || st.Uid == 0 {
		return 0, false
	}
	return int(st.Uid), true
}
