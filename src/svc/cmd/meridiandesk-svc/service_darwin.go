// Mac 的开机自启（R-011）：组网服务是 LaunchDaemon（root，开机就跑、退出就重拉），后台模式是 LaunchAgent（用户登录后在图形会话里跑）。
package main

import (
	"context"
	"encoding/xml"
	"flag"
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
)

const (
	daemonLabel = "com.meridiandesk.svc"
	agentLabel  = "com.meridiandesk.agent"
	daemonPlist = "/Library/LaunchDaemons/" + daemonLabel + ".plist"
	agentPlist  = "/Library/LaunchAgents/" + agentLabel + ".plist"
)

// runAsService：launchd 直接跑本程序，按普通进程处理信号即可。
func runAsService(func(context.Context) error) (bool, error) { return false, nil }

// install 写 LaunchDaemon（和可选的两个 LaunchAgent）并让 launchd 加载组网服务。要 root（sudo）。
// 用法：meridiandesk-svc install [-agent <主界面可执行文件路径>] [-host <推流程序路径>]
func install(args []string) error {
	fs := flag.NewFlagSet("install", flag.ContinueOnError)
	agent := fs.String("agent", "", "主界面可执行文件的完整路径：登记成用户登录后以 --agent 启动")
	host := fs.String("host", "", "推流程序的完整路径：登记成用户 LaunchAgent，由组网服务守护拉起（R-009）")
	if err := fs.Parse(args); err != nil {
		return err
	}
	exe, err := os.Executable()
	if err != nil {
		return err
	}
	if err := writeDaemonPlist(daemonPlist, exe); err != nil {
		return err
	}
	if *host != "" {
		abs, err := filepath.Abs(*host)
		if err != nil {
			return err
		}
		// 不自动拉起、不让 launchd 重拉：守护按 R-009 的规则决定（host_darwin.go）
		if err := writePlist(hostPlist, hostLabel, []string{abs}, "Aqua", "", false, keepNever); err != nil {
			return err
		}
	}
	if *agent != "" {
		abs, err := filepath.Abs(*agent)
		if err != nil {
			return err
		}
		// Aqua：只在有人登录到图形界面时跑；登录窗口阶段没有后台模式，推流也在等登录（R-011“等待本机登录”）。
		// 崩溃了 launchd 重拉；用户在菜单栏点「退出」（正常退出）就不拉，否则退不掉、也拖不进废纸篓
		//（2026-12-14 用户：“之前装的无法卸载无法退出，在活动监视器退出不了”）。
		if err := writePlist(agentPlist, agentLabel, []string{abs, "--agent"}, "Aqua", "", true, keepUnlessQuit); err != nil {
			return err
		}
	}
	return launchctl("bootstrap", "system", daemonPlist)
}

// uninstall 让 launchd 卸下组网服务并删掉两个 plist。没装过的部分跳过。
func uninstall() error {
	_ = launchctl("bootout", "system/"+daemonLabel) // 没加载时会报错，不影响删文件
	for _, p := range []string{daemonPlist, agentPlist, hostPlist} {
		if err := os.Remove(p); err != nil && !os.IsNotExist(err) {
			return err
		}
	}
	return nil
}

// writeDaemonPlist 写组网服务的 LaunchDaemon。
//
// 类型写明 Interactive：不写的话 launchd 当成后台杂务，限制它的处理器时间和读写（man launchd.plist）。串流的每个包都要
// 经这个进程加解密，2026-12-22 用户的 M1 上它的调度优先级是 20，普通软件 31 起，电脑一忙包就排在后面。
// Interactive 和前台软件一样不受限；不用 Adaptive：那要靠 XPC 请求提高优先级，这个服务没有。
func writeDaemonPlist(path, exe string) error {
	return writePlist(path, daemonLabel, []string{exe}, "", "Interactive", true, keepAlways)
}

// launchd 的 KeepAlive 取值（writePlist）。
const (
	keepAlways     = "<true/>"                                        // 组网服务：退出就重拉
	keepNever      = "<false/>"                                       // 推流进程：由组网服务守护（R-009），launchd 不管
	keepUnlessQuit = "<dict><key>SuccessfulExit</key><false/></dict>" // 后台模式：崩溃重拉，正常退出不拉
)

// writePlist 写一个 launchd plist。sessionType、processType 是 launchd 的 LimitLoadToSessionType、ProcessType，空的不写；
// runAtLoad：加载（开机、登录）时就拉起；keepAlive 是上面三种之一。
func writePlist(path, label string, argv []string, sessionType, processType string, runAtLoad bool, keepAlive string) error {
	var b strings.Builder
	esc := func(s string) string {
		var e strings.Builder
		xml.EscapeText(&e, []byte(s))
		return e.String()
	}
	b.WriteString(`<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>Label</key><string>` + esc(label) + `</string>
	<key>ProgramArguments</key>
	<array>
`)
	for _, a := range argv {
		b.WriteString("\t\t<string>" + esc(a) + "</string>\n")
	}
	load := "<false/>"
	if runAtLoad {
		load = "<true/>"
	}
	b.WriteString("\t</array>\n\t<key>RunAtLoad</key>" + load + "\n\t<key>KeepAlive</key>" + keepAlive + "\n")
	if sessionType != "" {
		b.WriteString("\t<key>LimitLoadToSessionType</key><string>" + esc(sessionType) + "</string>\n")
	}
	if processType != "" {
		b.WriteString("\t<key>ProcessType</key><string>" + esc(processType) + "</string>\n")
	}
	b.WriteString("</dict>\n</plist>\n")
	// launchd 要求 plist 属主 root、别人不能写，否则拒绝加载
	return os.WriteFile(path, []byte(b.String()), 0o644)
}

func launchctl(args ...string) error {
	if out, err := exec.Command("/bin/launchctl", args...).CombinedOutput(); err != nil {
		return fmt.Errorf("launchctl %s：%w（%s）", strings.Join(args, " "), err, strings.TrimSpace(string(out)))
	}
	return nil
}
