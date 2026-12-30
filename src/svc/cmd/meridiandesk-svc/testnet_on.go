//go:build fakenet

package main

import (
	"context"
	"errors"
	"fmt"
	"io"
	"log/slog"
	stdnet "net"
	"net/netip"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"sync/atomic"
	"time"

	"meridiandesk/svc/about"
	"meridiandesk/svc/config"
	"meridiandesk/svc/daemon"
	"meridiandesk/svc/guard"
	"meridiandesk/svc/history"
	onet "meridiandesk/svc/net"
	"meridiandesk/svc/net/fakenet"
	"meridiandesk/svc/node"
	"meridiandesk/svc/pairing"
	"meridiandesk/svc/peercache"
	"meridiandesk/svc/trust"
	"meridiandesk/svc/update"
)

// runTestNet 用假组网跑完整的组网服务（design.md「验收驱动层架构」）。只在 build tag fakenet 的测试构建里存在。
//
// 环境变量由驱动层设：MERIDIANDESK_FAKENET（假组网服务器地址）、MERIDIANDESK_FAKENET_TOKEN（这台电脑的令牌）、
// MERIDIANDESK_INSTALL_ID、MERIDIANDESK_FAKE_OS（win / mac），可选 MERIDIANDESK_FAKE_PROTOCOL（如 2.0）、MERIDIANDESK_FAKE_VERSION_TABLE
// （如 1=0.1;2=2.0）：假装是别的设备间协议版本，测“版本过旧”（T-R017）。本机接口不用命名管道，监听回环地址的随机端口，
// 把地址写进数据目录的 ipc.addr、hostctl.addr，一台机器上能跑好几台“电脑”。
// 自动更新（R-014）：MERIDIANDESK_UPDATE_URL、MERIDIANDESK_UPDATE_KEY 是驱动扮演的发布页（回环地址上的 http）和它的公钥；
// 装新版本由 fakeInstall 扮演。
func runTestNet(ctx context.Context, dir string, settings config.Settings, log *slog.Logger) (bool, error) {
	base := os.Getenv("MERIDIANDESK_FAKENET")
	if base == "" {
		return false, nil
	}
	fn, err := fakenet.New(base, os.Getenv("MERIDIANDESK_FAKENET_TOKEN"))
	if err != nil {
		return true, err
	}
	// 每次下发的状态（含登录、电源）先让组网服务同步应用完、再回报：驱动等到回报就能断定防睡眠声明已经跟上（Fleet.idle）
	var nd atomic.Pointer[node.Node]
	go fn.Run(ctx, func() {
		if n := nd.Load(); n != nil {
			n.SystemChanged()
			n.Discover(ctx) // 和新出现的电脑握完手再回报：驱动读列表时不会差一台（Node.Discover）
		}
	})
	select {
	case <-fn.Ready():
	case <-ctx.Done():
		return true, nil
	}
	osName := os.Getenv("MERIDIANDESK_FAKE_OS")
	osDisplay := map[string]string{"win": "Windows 11 专业版", "mac": "macOS 15.4"}[osName]
	if fn.System().Edition() == guard.EditionWinHome { // 驱动加电脑时定的版本（R-010 家庭版），第一份状态里已有
		osDisplay = "Windows 11 家庭版"
	}
	// 电脑形态由驱动加电脑时定（live.py MERIDIANDESK_FAKE_FORM），没定时 Win 按台式机、Mac 按笔记本，同 guard.ReadHardware 的缺省
	form := os.Getenv("MERIDIANDESK_FAKE_FORM")
	if form == "" {
		form = map[string]string{"win": guard.FormDesktop, "mac": guard.FormLaptop}[osName]
	}
	// 定时测延迟默认不开（会刷新连接方式，用例靠“重新检测”控制它）；tools/dev/fake_pair.py 看界面时开
	every, _ := time.ParseDuration(os.Getenv("MERIDIANDESK_LATENCY_EVERY"))
	// 测试构建用普通文件存推流服务端身份（发布构建用 DPAPI / 钥匙串，identity_*.go）
	id, err := pairing.LoadIdentity(pairing.FileStore(filepath.Join(dir, "stream-identity.json")))
	if err != nil {
		return true, err
	}
	peers, err := peercache.Load(filepath.Join(dir, "peers.json"))
	if err != nil {
		return true, err
	}
	phones, err := pairing.LoadPhones(filepath.Join(dir, "trust.json"))
	if err != nil {
		return true, err
	}
	always, err := trust.LoadAlways(filepath.Join(dir, "trust.json"))
	if err != nil {
		return true, err
	}
	proto, table, err := fakeProtocol()
	if err != nil {
		return true, err
	}
	appVersion := installedVersion(dir, version)
	upd, err := update.New(update.Options{ManifestURL: os.Getenv("MERIDIANDESK_UPDATE_URL"), PublicKey: os.Getenv("MERIDIANDESK_UPDATE_KEY"),
		Current: appVersion, OS: osName, Dir: filepath.Join(dir, "update"), AllowHTTP: true,
		PrepareDir: func(d string) error { _ = os.RemoveAll(d); return os.Mkdir(d, 0o700) }, Install: fakeInstall(dir, log)})
	if err != nil {
		return true, err
	}
	n := node.New(node.Options{Net: fn, Clock: fn.Clock(), Log: log, Settings: settings, Peers: peers, Protocol: proto, VersionTable: table,
		SaveSettings: func(s config.Settings) error { return config.Save(filepath.Join(dir, "settings.json"), s) },
		AppVersion:   appVersion, InstallID: os.Getenv("MERIDIANDESK_INSTALL_ID"), OS: osName, OSDisplay: osDisplay, FormFactor: form, LatencyEvery: every, Identity: id, Phones: phones,
		Always: always, History: history.Open(filepath.Join(dir, "history.jsonl")),
		System: fn.System(), InsecureLocal: true, // 本机通道是回环端口，驱动扮演后台模式（design.md「验收驱动层架构」）
		LaunchHost: fakeHostLauncher, HostChanged: hostPIDFile(filepath.Join(dir, "host.pid"), log),
		About: about.New(appVersion, commit, sourceURL, osName), Updater: upd,
		// 本机网卡由驱动写进 fake-adapters.txt（driver.py set_adapters，R-030），不看开发机自己的网卡；问得勤些，用例不用干等
		ProxyTun: func() string { return guard.MatchProxyTun(fakeAdapters(dir)) }, LocalEvery: 300 * time.Millisecond,
		// 截图工具用它看“官方 Tailscale 也开着”的提醒，不看开发机自己的
		OfficialClient: func() bool { return os.Getenv("MERIDIANDESK_FAKE_OFFICIAL") == "1" },
		// 更新装完重新打开主界面（R-028）：驱动扮演主界面，打开一次就在 ui-opened 里记一行，驱动数行数
		Updated: node.VersionChanged(dir, appVersion), OpenUI: uiOpenedFile(filepath.Join(dir, "ui-opened"), log),
		// 托盘菜单「重启」：测试构建不真退出（没有服务管理器来拉），在 restart-requested 里记一行给驱动看
		Restart: func(reopenUI bool) { appendLine(filepath.Join(dir, "restart-requested"), fmt.Sprint(reopenUI), log) },
		// 公网直连（R-036）：假组网里的“公网 IPv6 地址”是回环 ::1，入口端口随机；驱动设 MERIDIANDESK_FAKE_IPV6=none 扮演没有公网 IPv6
		PublicIPv6: fakePublicIPv6})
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

// fakePublicIPv6 是验收测试构建的“本机公网 IPv6”：默认回环 ::1（真的 TLS 监听，同一台机器上的另一台“电脑”连得进来），
// MERIDIANDESK_FAKE_IPV6=none 时没有。
func fakePublicIPv6() (netip.Addr, bool) {
	if os.Getenv("MERIDIANDESK_FAKE_IPV6") == "none" {
		return netip.Addr{}, false
	}
	return netip.IPv6Loopback(), true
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

// runReal 在测试构建里不存在：测试构建只跑假组网，没设 MERIDIANDESK_FAKENET 就直接报错，免得误当成正式服务用。
func runReal(context.Context, string, config.Settings, *slog.Logger) error {
	return errors.New("这是验收测试构建，只能在 MERIDIANDESK_FAKENET 下运行")
}

// fakeProtocol 读驱动设的协议版本和版本表；没设时返回零值，node 用本版本的。
func fakeProtocol() (node.Version, map[uint32]string, error) {
	var v node.Version
	if s := os.Getenv("MERIDIANDESK_FAKE_PROTOCOL"); s != "" {
		maj, min, _ := strings.Cut(s, ".")
		a, err1 := strconv.ParseUint(maj, 10, 32)
		b, err2 := strconv.ParseUint(min, 10, 32)
		if err := errors.Join(err1, err2); err != nil {
			return v, nil, fmt.Errorf("MERIDIANDESK_FAKE_PROTOCOL=%q: %w", s, err)
		}
		v = node.Version{Major: uint32(a), Minor: uint32(b)}
	}
	var table map[uint32]string
	if s := os.Getenv("MERIDIANDESK_FAKE_VERSION_TABLE"); s != "" {
		table = map[uint32]string{}
		for _, kv := range strings.Split(s, ";") {
			k, val, _ := strings.Cut(kv, "=")
			m, err := strconv.ParseUint(k, 10, 32)
			if err != nil {
				return v, nil, fmt.Errorf("MERIDIANDESK_FAKE_VERSION_TABLE=%q: %w", s, err)
			}
			table[uint32(m)] = val
		}
	}
	return v, table, nil
}

// fakeHostLauncher 拉起占位的推流进程：本程序的 fakehost 子命令，什么都不做，标准输入关了就退出——
// 组网服务被驱动结束时它跟着退，不留孤儿进程。推流进程的 hostctl 那一端仍由驱动扮演（live.py），
// 占位进程只让守护有个真进程可拉、可等、可被驱动结束（R-009，T-R009-1～6）。
func fakeHostLauncher() (daemon.Process, error) {
	exe, err := os.Executable()
	if err != nil {
		return nil, err
	}
	cmd := exec.Command(exe, "fakehost")
	stdin, err := cmd.StdinPipe()
	if err != nil {
		return nil, err
	}
	if err := cmd.Start(); err != nil {
		return nil, err
	}
	return &execProc{cmd: cmd, stdin: stdin}, nil
}

type execProc struct {
	cmd   *exec.Cmd
	stdin interface{ Close() error }
}

func (p *execProc) Wait() error { return p.cmd.Wait() }
func (p *execProc) Kill() error { p.stdin.Close(); return p.cmd.Process.Kill() }
func (p *execProc) PID() int    { return p.cmd.Process.Pid }

// hostPIDFile 把在跑的推流进程号写进 file（没在跑时删掉）。守护处理完拉起、退出后才调：
// 驱动结束进程后等这个文件消失，就知道守护已经按当时的（假）时间记下了这次退出。
func hostPIDFile(file string, log *slog.Logger) func(int) {
	return func(pid int) {
		if pid == 0 {
			if err := os.Remove(file); err != nil && !os.IsNotExist(err) {
				log.Warn("删推流进程号文件失败", "err", err)
			}
			return
		}
		if err := config.WriteFileAtomic(file, []byte(strconv.Itoa(pid))); err != nil {
			log.Warn("写推流进程号文件失败", "err", err)
		}
	}
}

// fakeHost 是占位推流进程本身：一直读标准输入，读到头（组网服务关了管道或退出了）就结束。
func fakeHost() error {
	_, _ = io.Copy(io.Discard, os.Stdin)
	return nil
}

// installedVersion 是这台“电脑”装着的版本：假安装程序装过新版本时用它写下的版本号（fakeInstall），否则是编进来的版本。
func installedVersion(dir, built string) string {
	if b, err := os.ReadFile(filepath.Join(dir, "installed-version")); err == nil {
		return strings.TrimSpace(string(b))
	}
	return built
}

// fakeInstall 扮演安装程序：真的安装程序（msiexec / installer）会停掉组网服务、换上新程序、再启动它。
// 这里记下新版本号，等 ApplyUpdate 回复发出去后退出；驱动看到进程退出，用同一个数据目录重新启动它
// （live.Live.finish_update），新进程按 installedVersion 报新版本。设置、配对、分享记录都在数据目录里，原样留着。
func fakeInstall(dir string, log *slog.Logger) func(string, *os.File, string) error {
	return func(_ string, _ *os.File, v string) error {
		if err := config.WriteFileAtomic(filepath.Join(dir, "installed-version"), []byte(v)); err != nil {
			return err
		}
		go func() {
			time.Sleep(200 * time.Millisecond)
			log.Info("假安装程序：停掉组网服务换新版本", "version", v)
			os.Exit(0)
		}()
		return nil
	}
}

// fakeAdapters 读驱动写的本机网卡列表（一行一块，都当作开着）；没有文件就是没有网卡。
func fakeAdapters(dir string) []string {
	b, err := os.ReadFile(filepath.Join(dir, "fake-adapters.txt"))
	if err != nil {
		return nil
	}
	var names []string
	for _, l := range strings.Split(string(b), "\n") {
		if l = strings.TrimSpace(l); l != "" {
			names = append(names, l)
		}
	}
	return names
}

// uiOpenedFile 扮演“把主界面拉进控制台会话”：每打开一次往 path 里追加一行（R-028，driver.py main_window_opened）。
func uiOpenedFile(path string, log *slog.Logger) func() {
	return func() {
		f, err := os.OpenFile(path, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o600)
		if err != nil {
			log.Warn("记“打开主界面”失败", "err", err)
			return
		}
		defer f.Close()
		_, _ = f.WriteString("opened\n")
	}
}

// appendLine 在 path 末尾加一行（驱动数行数、读内容）。
func appendLine(path, line string, log *slog.Logger) {
	f, err := os.OpenFile(path, os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o600)
	if err != nil {
		log.Warn("记一行失败", "path", path, "err", err)
		return
	}
	defer f.Close()
	_, _ = f.WriteString(line + "\n")
}
