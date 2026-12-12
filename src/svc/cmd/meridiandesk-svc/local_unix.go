//go:build !windows

package main

import (
	stdnet "net"
	"os"
)

// 本机通道（ipc.proto、hostctl.proto 开头）：Unix 套接字。
// 两个套接字都要让普通用户连：主界面是用户进程；Mac 的推流进程也是用户身份（单向门 U-11，读不了 System 钥匙串）。
//
// ipc 里提示条回报、允许弹窗、后台模式订阅只认控制台用户运行的、登记过的主界面（localcreds_darwin.go，K-05）。
// 还没做的：hostctl 只认推流进程本身、用 audit token 校验代码签名，随守护（K-07）和打包签名（K-12）。
const (
	ipcSock  = "/var/run/meridiandesk.sock"
	hostSock = "/var/run/meridiandesk-host.sock"
)

func listenLocal() (ipc, host stdnet.Listener, err error) {
	if ipc, err = listenSock(ipcSock); err != nil {
		return nil, nil, err
	}
	if host, err = listenSock(hostSock); err != nil {
		ipc.Close()
		return nil, nil, err
	}
	return ipc, host, nil
}

func listenSock(path string) (stdnet.Listener, error) {
	os.Remove(path) // 上次没正常退出留下的
	l, err := stdnet.Listen("unix", path)
	if err != nil {
		return nil, err
	}
	if err := os.Chmod(path, 0o666); err != nil {
		l.Close()
		return nil, err
	}
	return l, nil
}
