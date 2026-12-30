//go:build !fakenet

package main

import (
	"context"
	"crypto/rand"
	"fmt"
	"log/slog"
	stdnet "net"
	"os"
	"path/filepath"
	"runtime"
	"strings"
	"time"

	"meridiandesk/svc/about"
	"meridiandesk/svc/clock"
	"meridiandesk/svc/config"
	"meridiandesk/svc/direct"
	"meridiandesk/svc/guard"
	"meridiandesk/svc/history"
	onet "meridiandesk/svc/net"
	"meridiandesk/svc/net/tsnode"
	"meridiandesk/svc/node"
	"meridiandesk/svc/pairing"
	"meridiandesk/svc/peercache"
	"meridiandesk/svc/trust"
	"meridiandesk/svc/update"
)

// runReal 是发布构建的组网服务：内嵌 tailscaled、本机通道、登录后在组网地址上开设备间协议（K-01）。
// 注册成 Windows 服务在 Win 安装包里做（packaging/win/meridiandesk.wxs，K-12）；Mac 的 LaunchDaemon 随 Mac 安装包做。
func runReal(ctx context.Context, dir string, settings config.Settings, log *slog.Logger) error {
	settingsPath := filepath.Join(dir, "settings.json")
	if settings.InstallID == "" {
		settings.InstallID = uuid4()
		if err := config.Save(settingsPath, settings); err != nil {
			return err
		}
	}
	id, err := pairing.LoadIdentity(identityStore(dir))
	if err != nil {
		return err
	}
	// 已配对 iPhone（R-019）：读不出来就不启动——当成空名单会让主人的 iPhone 悄悄连不上，也看不出为什么
	phones, err := pairing.LoadPhones(filepath.Join(dir, "trust.json"))
	if err != nil {
		return err
	}
	// 总是允许名单（R-006 第 3 条）同理：坏了就不启动，不当成空名单（被分享人悄悄要重新弹窗、也看不出为什么）
	always, err := trust.LoadAlways(filepath.Join(dir, "trust.json"))
	if err != nil {
		return err
	}
	ts, err := tsnode.Start(ctx, tsnode.Options{StateDir: filepath.Join(dir, "tailscale"),
		Logf: tailscaledLog(log)})
	if err != nil {
		return err
	}
	ipcLn, hostLn, err := listenLocal()
	if err != nil {
		return err
	}
	peers, err := peercache.Load(filepath.Join(dir, "peers.json"))
	if err != nil {
		log.Warn("对端缓存读不出来，离线的电脑先不显示", "err", err) // 缓存丢了不影响连接，照常启动
	}
	hw := guard.ReadHardware()
	osName := map[string]string{"windows": "win", "darwin": "mac"}[runtime.GOOS]
	manifestURL := updateURL
	if updateToken == "" {
		manifestURL = "" // 没给令牌读不了私有发布仓库：当开发构建，不检查更新
	}
	upd, err := update.New(update.Options{ManifestURL: manifestURL, Token: updateToken, PublicKey: releaseKey, Current: version, OS: osName,
		Dir: filepath.Join(dir, "update"), Install: update.RunInstaller})
	if err != nil {
		return err
	}
	n := node.New(node.Options{Net: ts, Clock: clock.Real{}, Log: log, Settings: settings, Peers: peers,
		OSDisplay: hw.OSDisplay, FormFactor: hw.FormFactor, LatencyEvery: 5 * time.Second,
		SaveSettings: func(s config.Settings) error { return config.Save(settingsPath, s) },
		AppVersion:   version, InstallID: settings.InstallID, Identity: id, Phones: phones, Always: always,
		History: history.Open(filepath.Join(dir, "history.jsonl")), System: guard.NewSystem(), PauseAirDrop: guard.NewAirDropPause(log), OS: osName,
		LocalCreds: localCreds(), LaunchAgent: agentLauncher(log), LaunchHost: hostLauncher(log), HostFollowsAgent: runtime.GOOS == "darwin", StreamPortTaken: guard.StreamPortTaken,
		ResetPermissions: guard.PermissionReset(filepath.Join(dir, "permissions-reset"), version),
		About:            about.New(version, commit, sourceURL, osName), Updater: upd, OfficialClient: guard.OfficialClientRunning,
		ProxyTun: guard.ProxyTun, Updated: node.VersionChanged(dir, version), OpenUI: uiLauncher(log),
		// 托盘菜单「重启」：直接退出，不报“已停止”，系统服务管理器当作意外退出、按恢复操作 5 秒后拉起（service_windows.go）；
		// Mac 的 launchd KeepAlive 同理
		ReopenUI: node.TakeReopenMark(dir), AgentRestart: node.TakeRestartMark(dir), Restart: func(reopenUI bool) {
			node.WriteRestartMark(dir)
			if reopenUI {
				node.WriteReopenMark(dir)
			}
			log.Info("要求重启组网服务（托盘菜单或主人远程重启），退出等系统重新拉起")
			os.Exit(3)
		},
		PublicIPv6: direct.PublicIPv6, DirectPort: direct.Port}) // 公网直连（R-036）
	go servePeerWhenOnline(ctx, ts, n, log)
	return n.ServeLocal(ctx, ipcLn, hostLn)
}

// servePeerWhenOnline 等登录组网、有了组网地址再开设备间协议的端口；地址变了（换账号重新登录）就关掉旧监听
// （ServePeer 随之返回）、在新地址上再开一个。
func servePeerWhenOnline(ctx context.Context, net onet.Tailnet, n *node.Node, log *slog.Logger) {
	var addr string
	var ln stdnet.Listener
	defer func() {
		if ln != nil {
			ln.Close()
		}
	}()
	for {
		ch := net.Changed()
		if a := net.State().Self.Addr; a != addr {
			if ln != nil {
				ln.Close()
				ln = nil
			}
			addr = a
			if a != "" {
				l, err := net.Listen(onet.PeerPort)
				if err != nil {
					log.Error("设备间协议监听失败", "err", err)
					addr = "" // 下次变化时再试
				} else {
					ln = l
					go func() { _ = n.ServePeer(ctx, l) }()
					log.Info("设备间协议已开", "addr", a)
				}
			}
		}
		select {
		case <-ctx.Done():
			return
		case <-ch:
		}
	}
}

// uuid4 生成安装编号。
func uuid4() string {
	b := make([]byte, 16)
	if _, err := rand.Read(b); err != nil {
		panic(err)
	}
	b[6] = b[6]&0x0f | 0x40
	b[8] = b[8]&0x3f | 0x80
	return fmt.Sprintf("%x-%x-%x-%x-%x", b[0:4], b[4:6], b[6:8], b[8:10], b[10:])
}

// pathLogMarks 是 tailscaled 日志里和“直连还是中继”有关的几类行：选定 / 换了到某台电脑的路径（now using）、
// 本机网络探测结果（netcheck report：UDP 通不通、NAT 是否随目的地变端口、IPv6）、本机对外地址变了、换了常用中继。
// 用户 2026-12-11 两次问“为什么变中继了”，日志里却什么都没有（tailscaled 的日志原来全按调试级别丢掉）。
// 另加我们自己在 tsnode 里记的 “meridiandesk:” 行（重启后沿用登录，2026-12-11）和“绕过本机 VPN”行（只有条数和网卡名，
// 没有地址；2026-12-30 查中继时发现它一直没写进日志）。
var pathLogMarks = []string{"now using", "netcheck: report", "endpoints changed", "home is now derp", "meridiandesk:", "绕过本机 VPN"}

// tailscaledLog 把 tailscaled 的日志交给服务日志：pathLogMarks 那几类按 INFO 写进 svc.log，其余按调试级别（平时不写）。
// 这几类行里有本机和对方的外网地址，只留在本机日志文件里，用户排查时自己看或发来。
func tailscaledLog(log *slog.Logger) func(string, ...any) {
	return func(f string, a ...any) {
		line := fmt.Sprintf(f, a...)
		for _, m := range pathLogMarks {
			if strings.Contains(line, m) {
				log.Info(line, "from", "tailscaled")
				return
			}
		}
		log.Debug(line, "from", "tailscaled")
	}
}
