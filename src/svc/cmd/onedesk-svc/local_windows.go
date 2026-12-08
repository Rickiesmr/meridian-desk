//go:build windows

package main

import (
	stdnet "net"

	"github.com/tailscale/go-winio"
)

// 本机通道（ipc.proto、hostctl.proto 开头）。权限用命名管道的安全描述符（SDDL）卡：
//   - ipc：SYSTEM、管理员全部权限，交互式登录用户（IU）读写——单向门 U-7“本机任何交互式登录用户能连”；
//   - hostctl：只有 SYSTEM（推流进程由组网服务以 SYSTEM 身份拉起）。
//
// 还没做的（K-05 安全细则）：hostctl 再校验对端进程映像路径和签名；ipc 危险操作只认当前控制台会话。
const (
	ipcPipe  = `\\.\pipe\onedesk`
	hostPipe = `\\.\pipe\onedesk-host`
	ipcSDDL  = "D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;IU)"
	hostSDDL = "D:P(A;;GA;;;SY)"
)

func listenLocal() (ipc, host stdnet.Listener, err error) {
	if ipc, err = winio.ListenPipe(ipcPipe, &winio.PipeConfig{SecurityDescriptor: ipcSDDL}); err != nil {
		return nil, nil, err
	}
	if host, err = winio.ListenPipe(hostPipe, &winio.PipeConfig{SecurityDescriptor: hostSDDL}); err != nil {
		ipc.Close()
		return nil, nil, err
	}
	return ipc, host, nil
}
