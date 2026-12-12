// Mac 本机通道的调用方身份（node/local.go，design.md「提示条判定规则」第 2 条）。
// Unix 套接字建连接时用 LOCAL_PEERPID、LOCAL_PEERCRED 取对端进程号和用户，再用 kern.procargs2 取它的程序路径。
package main

import (
	"bytes"
	"context"
	"errors"
	"log/slog"
	stdnet "net"
	"os"
	"path/filepath"
	"syscall"

	"golang.org/x/sys/unix"
	"google.golang.org/grpc/credentials"

	"meridiandesk/svc/plistx"
)

// localCreds 返回本机通道的传输凭据。
func localCreds() credentials.TransportCredentials { return sockCreds{} }

// agentLauncher：Mac 的后台模式由 launchd 在用户登录时按 LaunchAgent 拉起，组网服务不用拉。
func agentLauncher(*slog.Logger) func() { return nil }

type sockCreds struct{}

// ServerHandshake 只取对端身份、不改连接。取不到时身份为空，node 把它当“不是后台模式”（宁可拒绝）。
func (sockCreds) ServerHandshake(conn stdnet.Conn) (stdnet.Conn, credentials.AuthInfo, error) {
	c := &sockCaller{uid: -1}
	if uc, ok := conn.(*stdnet.UnixConn); ok {
		if raw, err := uc.SyscallConn(); err == nil {
			_ = raw.Control(func(fd uintptr) {
				pid, err1 := unix.GetsockoptInt(int(fd), unix.SOL_LOCAL, unix.LOCAL_PEERPID)
				cred, err2 := unix.GetsockoptXucred(int(fd), unix.SOL_LOCAL, unix.LOCAL_PEERCRED)
				if err1 == nil && err2 == nil {
					c.pid, c.uid = pid, int(cred.Uid)
				}
			})
		}
	}
	if c.pid > 0 {
		c.path = procPath(c.pid)
	}
	return conn, c, nil
}

// ClientHandshake：本机通道凭据只用在服务端。
func (sockCreds) ClientHandshake(context.Context, string, stdnet.Conn) (stdnet.Conn, credentials.AuthInfo, error) {
	return nil, nil, errors.New("本机通道凭据只用在服务端")
}

// Info 是 gRPC 要的协议说明。
func (sockCreds) Info() credentials.ProtocolInfo {
	return credentials.ProtocolInfo{SecurityProtocol: "meridiandesk-sock"}
}

// Clone：没有可变状态，返回自己。
func (p sockCreds) Clone() credentials.TransportCredentials { return p }

// OverrideServerName：服务端用不到。
func (sockCreds) OverrideServerName(string) error { return nil }

// sockCaller 是套接字对端进程的身份。
type sockCaller struct {
	pid, uid int
	path     string
}

// AuthType 是 gRPC 的 AuthInfo 要的名字。
func (*sockCaller) AuthType() string { return "meridiandesk-sock" }

// ConsoleAgent：对端用户就是控制台上的用户，程序路径就是安装时登记的主界面。
// 进程号有被复用的空子，代码签名（audit token + SecCode）随打包签名（K-12）加上。
func (c *sockCaller) ConsoleAgent() bool {
	fi, err := os.Stat("/dev/console")
	if err != nil || c.pid <= 0 {
		return false
	}
	st, ok := fi.Sys().(*syscall.Stat_t)
	if !ok || st.Uid == 0 || int(st.Uid) != c.uid {
		return false
	}
	agent := registeredAgent()
	return agent != "" && c.path != "" && filepath.Clean(c.path) == filepath.Clean(agent)
}

// procPath 用 kern.procargs2 取进程的程序路径：开头 4 字节是 argc，接着是以 0 结尾的程序路径。
func procPath(pid int) string {
	b, err := unix.SysctlRaw("kern.procargs2", pid)
	if err != nil || len(b) < 5 {
		return ""
	}
	b = b[4:]
	if i := bytes.IndexByte(b, 0); i >= 0 {
		b = b[:i]
	}
	return string(b)
}

// registeredAgent 是安装时登记的主界面路径（LaunchAgent plist 的 ProgramArguments 第一项）；没登记为空。
func registeredAgent() string {
	b, err := os.ReadFile(agentPlist)
	if err != nil {
		return ""
	}
	v, err := plistx.Decode(b)
	if err != nil {
		return ""
	}
	m, _ := v.(map[string]any)
	args, _ := m["ProgramArguments"].([]any)
	if len(args) == 0 {
		return ""
	}
	s, _ := args[0].(string)
	return s
}

// uiLauncher：Mac 的主界面由安装包（postinstall）打开，组网服务不开。
func uiLauncher(*slog.Logger) func() { return nil }
