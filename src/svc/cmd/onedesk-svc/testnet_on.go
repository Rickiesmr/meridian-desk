//go:build fakenet

package main

import (
	"context"
	"errors"
	"log/slog"
	stdnet "net"
	"os"
	"path/filepath"
	"sync/atomic"

	"onedesk/svc/config"
	onet "onedesk/svc/net"
	"onedesk/svc/net/fakenet"
	"onedesk/svc/node"
	"onedesk/svc/pairing"
)

// runTestNet 用假组网跑完整的组网服务（design.md「验收驱动层架构」）。只在 build tag fakenet 的测试构建里存在。
//
// 环境变量由驱动层设：ONEDESK_FAKENET（假组网服务器地址）、ONEDESK_FAKENET_TOKEN（这台电脑的令牌）、
// ONEDESK_INSTALL_ID、ONEDESK_FAKE_OS（win / mac）。本机接口不用命名管道，监听回环地址的随机端口，
// 把地址写进数据目录的 ipc.addr、hostctl.addr，一台机器上能跑好几台“电脑”。
func runTestNet(ctx context.Context, dir string, settings config.Settings, log *slog.Logger) (bool, error) {
	base := os.Getenv("ONEDESK_FAKENET")
	if base == "" {
		return false, nil
	}
	fn, err := fakenet.New(base, os.Getenv("ONEDESK_FAKENET_TOKEN"))
	if err != nil {
		return true, err
	}
	// 每次下发的状态（含登录、电源）先让组网服务同步应用完、再回报：驱动等到回报就能断定防睡眠声明已经跟上（Fleet.idle）
	var nd atomic.Pointer[node.Node]
	go fn.Run(ctx, func() {
		if n := nd.Load(); n != nil {
			n.SystemChanged()
		}
	})
	select {
	case <-fn.Ready():
	case <-ctx.Done():
		return true, nil
	}
	osName := os.Getenv("ONEDESK_FAKE_OS")
	osDisplay := map[string]string{"win": "Windows 11 专业版", "mac": "macOS 15.4"}[osName]
	// 测试构建用普通文件存推流服务端身份（发布构建用 DPAPI / 钥匙串，identity_*.go）
	id, err := pairing.LoadIdentity(pairing.FileStore(filepath.Join(dir, "stream-identity.json")))
	if err != nil {
		return true, err
	}
	n := node.New(node.Options{Net: fn, Clock: fn.Clock(), Log: log, Settings: settings,
		SaveSettings: func(s config.Settings) error { return config.Save(filepath.Join(dir, "settings.json"), s) },
		AppVersion:   version, InstallID: os.Getenv("ONEDESK_INSTALL_ID"), OS: osName, OSDisplay: osDisplay, Identity: id,
		System: fn.System(), InsecureLocal: true}) // 本机通道是回环端口，驱动扮演后台模式（design.md「验收驱动层架构」）
	nd.Store(n)
	// 节点建好（防睡眠已按设置声明）再开端口、写地址文件：驱动看到地址时这台电脑的状态已经是对的
	peerLn, err := fn.Listen(onet.PeerPort)
	if err != nil {
		return true, err
	}
	ipcLn, err := localListen(filepath.Join(dir, "ipc.addr"))
	if err != nil {
		return true, err
	}
	hostLn, err := localListen(filepath.Join(dir, "hostctl.addr"))
	if err != nil {
		return true, err
	}
	log.Info("假组网模式启动", "ipc", ipcLn.Addr().String(), "hostctl", hostLn.Addr().String())
	return true, n.Serve(ctx, peerLn, ipcLn, hostLn)
}

// localListen 监听回环地址随机端口，地址写进 file（先写临时文件再改名，驱动不会读到半截）。
func localListen(file string) (stdnet.Listener, error) {
	l, err := stdnet.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		return nil, err
	}
	tmp := file + ".tmp"
	if err := os.WriteFile(tmp, []byte(l.Addr().String()), 0o600); err != nil {
		l.Close()
		return nil, err
	}
	if err := os.Rename(tmp, file); err != nil {
		l.Close()
		return nil, err
	}
	return l, nil
}

// runReal 在测试构建里不存在：测试构建只跑假组网，没设 ONEDESK_FAKENET 就直接报错，免得误当成正式服务用。
func runReal(context.Context, string, config.Settings, *slog.Logger) error {
	return errors.New("这是验收测试构建，只能在 ONEDESK_FAKENET 下运行")
}
