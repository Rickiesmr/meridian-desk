// Mac 上拉起推流进程（R-009 守护；单向门 U-11）：推流进程是登录用户的 LaunchAgent（屏幕录制授权按程序记，
// 要在用户的图形会话里跑），由组网服务（root）用 launchctl kickstart 拉起。plist 里 KeepAlive 关着：
// 什么时候重拉由守护按 R-009 的规则定，不让 launchd 无限重拉（`meridiandesk-svc install -host`）。
// launchd 拉起的进程不是我们的子进程，所以按进程号每秒看一次它还在不在。
package main

import (
	"errors"
	"fmt"
	"log/slog"
	"os"
	"os/exec"
	"strconv"
	"strings"
	"syscall"
	"time"

	"meridiandesk/svc/daemon"
)

const (
	hostLabel = "com.meridiandesk.host"
	hostPlist = "/Library/LaunchAgents/" + hostLabel + ".plist"
)

// hostLauncher 返回守护用的拉起函数；没登记推流 LaunchAgent（开发机）时返回 nil，不守护。
func hostLauncher(log *slog.Logger) daemon.Launcher {
	if _, err := os.Stat(hostPlist); err != nil {
		log.Warn("没登记推流 LaunchAgent，不守护推流进程（开发时手动起）", "plist", hostPlist)
		return nil
	}
	return launchAgentHost
}

func launchAgentHost() (daemon.Process, error) {
	fi, err := os.Stat("/dev/console")
	if err != nil {
		return nil, err
	}
	st, ok := fi.Sys().(*syscall.Stat_t)
	if !ok || st.Uid == 0 {
		return nil, errors.New("屏幕前没人登录") // 守护在“等待本机登录”时是暂停的，正常走不到这里
	}
	target := fmt.Sprintf("gui/%d/%s", st.Uid, hostLabel)
	// -p 打印拉起后的进程号；-k 先结束可能还在跑的旧实例（远程重启时旧进程已由 Kill 结束，这里兜底）
	out, err := exec.Command("/bin/launchctl", "kickstart", "-kp", target).CombinedOutput()
	if err != nil {
		return nil, fmt.Errorf("launchctl kickstart %s：%w（%s）", target, err, strings.TrimSpace(string(out)))
	}
	fields := strings.Fields(string(out))
	if len(fields) == 0 {
		return nil, fmt.Errorf("launchctl kickstart 没给进程号：%q", out)
	}
	pid, err := strconv.Atoi(fields[len(fields)-1])
	if err != nil {
		return nil, fmt.Errorf("launchctl kickstart 的进程号读不出：%q", out)
	}
	return macProc(pid), nil
}

// macProc 是 launchd 拉起的推流进程，按进程号盯着。
type macProc int

func (p macProc) Wait() error {
	for syscall.Kill(int(p), 0) == nil {
		time.Sleep(time.Second)
	}
	return errors.New("推流进程已退出")
}

func (p macProc) Kill() error { return syscall.Kill(int(p), syscall.SIGKILL) }

func (p macProc) PID() int { return int(p) }
