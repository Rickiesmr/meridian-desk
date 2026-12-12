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
	if err := writePlist(daemonPlist, daemonLabel, []string{exe}, "", false); err != nil {
		return err
	}
	if *host != "" {
		abs, err := filepath.Abs(*host)
		if err != nil {
			return err
		}
		// 不自动拉起、不让 launchd 重拉：守护按 R-009 的规则决定（host_darwin.go）
		if err := writePlist(hostPlist, hostLabel, []string{abs}, "Aqua", true); err != nil {
			return err
		}
	}
	if *agent != "" {
		abs, err := filepath.Abs(*agent)
		if err != nil {
			return err
		}
		// Aqua：只在有人登录到图形界面时跑；登录窗口阶段没有后台模式，推流也在等登录（R-011“等待本机登录”）
		if err := writePlist(agentPlist, agentLabel, []string{abs, "--agent"}, "Aqua", false); err != nil {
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

// writePlist 写一个 launchd plist。supervised：由组网服务守护（推流进程），不随加载拉起、退出后 launchd 不重拉。
func writePlist(path, label string, argv []string, sessionType string, supervised bool) error {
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
	auto := "<true/>"
	if supervised {
		auto = "<false/>"
	}
	b.WriteString("\t</array>\n\t<key>RunAtLoad</key>" + auto + "\n\t<key>KeepAlive</key>" + auto + "\n")
	if sessionType != "" {
		b.WriteString("\t<key>LimitLoadToSessionType</key><string>" + esc(sessionType) + "</string>\n")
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
