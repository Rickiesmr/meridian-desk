//go:build windows

// Windows 本机通道的调用方身份（node/local.go，design.md「提示条判定规则」第 2 条）和把后台模式拉进控制台会话。
// 命名管道只在本机，不加密；建连接时用 GetNamedPipeClientProcessId 取对端进程，再取它的会话号和映像路径。
package main

import (
	"context"
	"errors"
	"fmt"
	"log/slog"
	stdnet "net"
	"path/filepath"
	"strings"
	"unsafe"

	"golang.org/x/sys/windows"
	"golang.org/x/sys/windows/registry"
	"google.golang.org/grpc/credentials"
)

// localCreds 返回本机通道的传输凭据。
func localCreds() credentials.TransportCredentials { return pipeCreds{} }

type pipeCreds struct{}

// ServerHandshake 只取对端身份、不改连接。取不到时身份为空，node 把它当“不是后台模式”（宁可拒绝）。
func (pipeCreds) ServerHandshake(conn stdnet.Conn) (stdnet.Conn, credentials.AuthInfo, error) {
	c := &pipeCaller{}
	if f, ok := conn.(interface{ Fd() uintptr }); ok { // go-winio 的管道连接
		var pid uint32
		if windows.GetNamedPipeClientProcessId(windows.Handle(f.Fd()), &pid) == nil &&
			windows.ProcessIdToSessionId(pid, &c.session) == nil {
			c.pid = pid
			c.path = imagePath(pid)
		}
	}
	return conn, c, nil
}

// ClientHandshake：本机通道凭据只用在服务端。
func (pipeCreds) ClientHandshake(context.Context, string, stdnet.Conn) (stdnet.Conn, credentials.AuthInfo, error) {
	return nil, nil, errors.New("本机通道凭据只用在服务端")
}

// Info 是 gRPC 要的协议说明。
func (pipeCreds) Info() credentials.ProtocolInfo {
	return credentials.ProtocolInfo{SecurityProtocol: "meridiandesk-pipe"}
}

// Clone：没有可变状态，返回自己。
func (p pipeCreds) Clone() credentials.TransportCredentials { return p }

// OverrideServerName：服务端用不到。
func (pipeCreds) OverrideServerName(string) error { return nil }

// pipeCaller 是命名管道对端进程的身份。
type pipeCaller struct {
	pid, session uint32
	path         string
}

// AuthType 是 gRPC 的 AuthInfo 要的名字。
func (*pipeCaller) AuthType() string { return "meridiandesk-pipe" }

// ConsoleAgent：对端在当前控制台会话里，映像路径就是安装时登记的主界面。
// 还没校验代码签名：现在的构建没签名，随打包（K-12）加上，那之前靠登记路径在只有管理员能写的目录里。
func (c *pipeCaller) ConsoleAgent() bool {
	if c.pid == 0 || c.session != windows.WTSGetActiveConsoleSessionId() {
		return false
	}
	agent := registeredAgent()
	return agent != "" && c.path != "" && strings.EqualFold(filepath.Clean(c.path), filepath.Clean(agent))
}

// String 写进日志：进程号、会话号（和当前控制台会话比）、映像路径（和登记的主界面路径比）。
func (c *pipeCaller) String() string {
	return fmt.Sprintf("pid=%d session=%d console=%d path=%q agent=%q", c.pid, c.session,
		windows.WTSGetActiveConsoleSessionId(), c.path, registeredAgent())
}

// imagePath 是进程的映像完整路径；取不到时为空。
func imagePath(pid uint32) string {
	h, err := windows.OpenProcess(windows.PROCESS_QUERY_LIMITED_INFORMATION, false, pid)
	if err != nil {
		return ""
	}
	defer windows.CloseHandle(h)
	buf := make([]uint16, windows.MAX_LONG_PATH)
	n := uint32(len(buf))
	if windows.QueryFullProcessImageName(h, 0, &buf[0], &n) != nil {
		return ""
	}
	return windows.UTF16ToString(buf[:n])
}

// registeredAgent 优先读取独立安装登记（R-022）。旧安装和开发注册仍以 HKLM Run 为准。
func registeredAgent() string {
	if k, err := registry.OpenKey(registry.LOCAL_MACHINE, `SOFTWARE\MeridianDesk`, registry.QUERY_VALUE); err == nil {
		path, _, readErr := k.GetStringValue("AgentPath")
		k.Close()
		if readErr == nil && filepath.IsAbs(path) {
			return path
		}
	}
	k, err := registry.OpenKey(registry.LOCAL_MACHINE, runKey, registry.QUERY_VALUE)
	if err != nil {
		return ""
	}
	defer k.Close()
	v, _, err := k.GetStringValue(agentValue)
	if err != nil {
		return ""
	}
	return commandPath(v)
}

// commandPath 取命令行的程序路径：带引号时取引号里的，否则取第一个空格前的。
func commandPath(cmd string) string {
	if rest, ok := strings.CutPrefix(cmd, `"`); ok {
		path, _, found := strings.Cut(rest, `"`)
		if !found {
			return ""
		}
		return path
	}
	path, _, _ := strings.Cut(cmd, " ")
	return path
}

// agentLauncher 返回 node.Options.LaunchAgent：用控制台会话用户的令牌启动登记的主界面（--agent）。
// 刚登录时系统按 Run 自启要等桌面起来、还有启动延迟，赶不上提示条 3 秒补出（D-16）；后台模式自己只留一个实例，
// 之后 Run 再拉起的那个会自己退出（src/app/meridiandeskui.cpp）。
// 带 --replace：组网服务只在屏幕前有人、几秒内却没有后台模式来订阅时才拉（node.ensureAgent），这时占着“只开一个”
// 位置的旧后台模式已经和服务断了线（2026-12-11 升级后遇到），新拉起的要结束它接管，而不是自己退出。
func agentLauncher(log *slog.Logger) func() {
	return func() {
		if err := launchUI("--agent --replace"); err != nil {
			log.Warn("把后台模式拉进控制台会话失败，等系统登录自启", "err", err)
		}
	}
}

// uiLauncher 返回 node.Options.OpenUI：更新装完时同样以控制台会话用户的身份打开主界面（R-028）。
// 主界面每个用户只开一个，已经开着的话新起的那个把它叫到前面后退出（src/app/singlewindow.cpp）。
func uiLauncher(log *slog.Logger) func() {
	return func() {
		if err := launchUI(""); err != nil {
			log.Warn("更新后重新打开主界面失败，用户自己打开就是新版本", "err", err)
		}
	}
}

// launchUI 在控制台会话里以登录用户的身份启动登记的主界面程序，args 接在程序路径后面（空就是打开主界面）。
func launchUI(args string) error {
	agent := registeredAgent()
	if agent == "" {
		return errors.New("没登记主界面路径")
	}
	var tok windows.Token
	if err := windows.WTSQueryUserToken(windows.WTSGetActiveConsoleSessionId(), &tok); err != nil {
		return fmt.Errorf("取控制台会话的用户令牌：%w", err)
	}
	defer tok.Close()
	var env *uint16
	if err := windows.CreateEnvironmentBlock(&env, tok, false); err != nil {
		return fmt.Errorf("建用户环境变量：%w", err)
	}
	defer windows.DestroyEnvironmentBlock(env)
	line := fmt.Sprintf(`"%s"`, agent)
	if args != "" {
		line += " " + args
	}
	cmd, err := windows.UTF16PtrFromString(line)
	if err != nil {
		return err
	}
	desktop, err := windows.UTF16PtrFromString(`winsta0\default`)
	if err != nil {
		return err
	}
	si := windows.StartupInfo{Cb: uint32(unsafe.Sizeof(windows.StartupInfo{})), Desktop: desktop}
	var pi windows.ProcessInformation
	if err := windows.CreateProcessAsUser(tok, nil, cmd, nil, nil, false, windows.CREATE_UNICODE_ENVIRONMENT, env, nil, &si, &pi); err != nil {
		return fmt.Errorf("启动主界面（%s）：%w", line, err)
	}
	windows.CloseHandle(pi.Thread)
	windows.CloseHandle(pi.Process)
	return nil
}
