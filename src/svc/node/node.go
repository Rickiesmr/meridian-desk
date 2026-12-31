// Package node 把组网服务的各模块接成一台电脑上运行的整体（K-01 曳光弹）：执行准入状态机的动作，
// 提供设备间协议（peer）、给主界面的本机接口（ipc）、给推流进程的控制通道（hostctl），并发现其他电脑。
// 规则在各自的包里（admission、net……），这里只接线（specs/001-一体化远控/design.md「接口」「关键流程」）。
//
// 并发：准入事件在 mu 里按到达顺序交给状态机，动作也在 mu 里发出（发到各条流的带缓冲通道，不阻塞），
// 所以动作的先后和事件的先后一致——这是第 4 步模型检查依赖的“单一写入者、先进先出”。
package node

import (
	"context"
	"crypto/rand"
	"crypto/tls"
	"encoding/hex"
	"errors"
	"log/slog"
	stdnet "net"
	"net/netip"
	"strconv"
	"sync"
	"sync/atomic"
	"time"

	"google.golang.org/grpc"
	"google.golang.org/grpc/credentials"
	"google.golang.org/grpc/credentials/insecure"
	"google.golang.org/grpc/keepalive"

	"meridiandesk/svc/about"
	"meridiandesk/svc/admission"
	"meridiandesk/svc/clock"
	"meridiandesk/svc/config"
	"meridiandesk/svc/daemon"
	"meridiandesk/svc/guard"
	"meridiandesk/svc/history"
	onet "meridiandesk/svc/net"
	"meridiandesk/svc/pairing"
	"meridiandesk/svc/peercache"
	"meridiandesk/svc/protocol/hostctlpb"
	"meridiandesk/svc/protocol/ipcpb"
	"meridiandesk/svc/protocol/peerpb"
	"meridiandesk/svc/timing"
	"meridiandesk/svc/trust"
	"meridiandesk/svc/update"
)

// ProtocolMajor、ProtocolMinor 是本版本说的设备间协议版本（peer.proto 文件开头的版本规则）。
const (
	ProtocolMajor = 1
	ProtocolMinor = 0
)

// DefaultVersionTable 是设备间协议大版本 → 第一个支持它的一体远控版本（peer.proto 文件开头的表，D-14）。
// 改大版本时在这里和 peer.proto 各加一行。
var DefaultVersionTable = map[uint32]string{1: "0.1"}

// Version 是设备间协议版本。
type Version struct{ Major, Minor uint32 }

// StreamPort 是推流进程在组网地址上监听的端口（Sunshine 默认 47989，design.md「推流授权」）。
const StreamPort = 47989

// Options 是新建 Node 的参数。
type Options struct {
	Net          onet.Tailnet
	Clock        clock.Clock
	Log          *slog.Logger
	Settings     config.Settings
	SaveSettings func(config.Settings) error
	AppVersion   string
	InstallID    string // 安装编号；同一台电脑的多个节点合成一行（R-004）
	OS           string // win / mac
	OSDisplay    string // 列表第二行的系统版本文字
	FormFactor   string // 电脑形态 guard.FormDesktop 等，列表图标和检查器渲染图用
	// LatencyEvery 是给别的电脑测延迟的间隔（列表上的“直连 12 毫秒”、检查器的延迟曲线）；0 不测。
	// 验收测试构建默认不测：测延迟会刷新连接方式，用例要靠“重新检测”控制它（T-R008）。
	LatencyEvery time.Duration
	// OfficialClient 回答本机是不是开着 Tailscale 官方客户端（D-11，guard.OfficialClientRunning），每 3 秒问一次，
	// 变了推给主界面的账号订阅（向导第 1 步提示先退出）。为空时当作没有：验收测试构建不看开发机上装没装官方客户端。
	OfficialClient func() bool
	// ProxyTun 回答本机开着的代理软件虚拟网卡名（R-030，guard.ProxyTun），和 OfficialClient 同一轮问，变了推给账号订阅
	// （设备页顶上提醒）。为空时当作没有：验收测试构建用驱动写的网卡列表（testnet_on.go）。
	ProxyTun func() string
	// LocalEvery 是问 OfficialClient、ProxyTun 的间隔；0 时 3 秒（用户在托盘点了退出、关了虚拟网卡，界面三秒内跟上）。
	LocalEvery time.Duration
	Identity   pairing.Identity // 推流服务端身份：经 hostctl.GetServerIdentity 给推流进程，证书随 Allowed 给控制端
	Phones     *pairing.Phones  // 已配对的 iPhone（trust.json，R-019）；为空时新建一个只在内存的
	Always     *trust.Always    // 总是允许名单（trust.json，R-006 第 3 条）；为空时新建一个只在内存的
	History    *history.Log     // 连接记录 history.jsonl（R-006 分享管理页）；为空时只在内存
	System     guard.System     // 防睡眠、防火墙、登录状态（guard/）
	Peers      *peercache.Cache // 对端缓存 peers.json；为空时新建一个只在内存的
	// Protocol、VersionTable 为零值时用 ProtocolMajor / ProtocolMinor 和 DefaultVersionTable。
	// 只有验收测试构建设：假装是别的版本，测“版本过旧”（T-R017）。
	Protocol     Version
	VersionTable map[uint32]string

	// LocalCreds 是本机通道（ipc、hostctl）的传输凭据：发布构建由它从对端进程取身份放进 AuthInfo（node/local.go）。
	LocalCreds credentials.TransportCredentials
	// InsecureLocal：不校验本机接口调用方。只有验收测试构建设（本机通道是回环端口，驱动扮演后台模式）。
	InsecureLocal bool
	// LaunchAgent 把主界面的后台模式拉进当前控制台会话（Win：刚登录时等不及系统的登录自启，D-16 的 3 秒）。
	// 为空时不拉（Mac 由 launchd 在登录时拉 LaunchAgent；测试构建由驱动扮演）。
	LaunchAgent func()
	// Updated：这次启动前装过新版本（VersionChanged）。和 OpenUI 一起用：更新装完重新打开主界面（R-028，node/reopen.go）。
	Updated bool
	// AgentRestart：这次启动是「重启」要求的（托盘菜单或主人远程重启，TakeRestartMark）：起来后不管有没有后台模式
	// 都拉一个新的（带 --replace 换掉旧的），整个软件才算重启过。
	AgentRestart bool
	// ReopenUI：这次启动是托盘菜单「重启」要求的、重启前主窗口开着（TakeReopenMark）。和 OpenUI 一起用，同 Updated。
	ReopenUI bool
	// Restart 让组网服务退出、由系统服务管理器重新拉起（托盘菜单「重启」，ipc.RestartService）；reopenUI 时先留下
	// 标记，下次启动打开主界面。为空时这个构建不能重启（回 UNAVAILABLE）。
	Restart func(reopenUI bool)
	// OpenUI 把主界面（不是后台模式）拉进当前控制台会话。为空时不开（Mac 由安装包自己打开；验收测试构建记进数据目录给驱动看）。
	OpenUI func()
	// HostFollowsAgent：后台模式都退出 agentGoneGrace 后暂停守护推流进程，后台模式回来再恢复。Mac 正式安装设：
	// 菜单栏「退出」后 App 里不能还有在跑的推流进程，否则访达不让拖进废纸篓（2026-12-14 用户：“拉到垃圾站直接卸载”）；
	// 没有后台模式时画不出提示条，本来也接不了控制（单向门 U-4），停掉推流不少什么。Win 不设：托盘退出后推流照常守护。
	HostFollowsAgent bool
	// LaunchHost 拉起一次推流进程，交给守护（daemon.Supervisor，R-009）。为空时不守护，状态一直报“正常运行”
	// （开发机上没装推流程序时，K-01 手动起推流进程实测）。
	LaunchHost daemon.Launcher
	// StreamPortTaken 报推流端口被别的程序占着（guard.StreamPortTaken）。推流进程没在跑时用来告诉本机主人原因
	// （ipc Settings.host_problem），端口空出来后自动重拉（node/hostport.go）。为空时不查：验收测试的电脑上可能装着真的软件占着端口。
	StreamPortTaken func() (int, bool)
	// ResetPermissions 清掉推流进程失效的隐私授权（guard.PermissionReset，只有 Mac 有；为空时不清）。返回清了哪几项。
	ResetPermissions func(screen, ax bool) ([]string, error)
	// HostChanged 在推流进程状态变了、状态已推给别的电脑之后调用，pid 是在跑的进程号（没在跑为 0）。
	// 只有验收测试构建设：把进程号写进数据目录，驱动据此结束进程、判断是否在跑。
	HostChanged func(pid int)
	// PauseAirDrop 暂停（true）或恢复（false）Mac 的隔空投送接口（guard/awdl.go，R-045）。为空时不做（Windows）。
	PauseAirDrop func(on bool) error
	// PublicIPv6 找本机公网固定 IPv6 地址（R-036 公网直连的入口开在它上面，direct.PublicIPv6）；为空时当作没有。
	// 验收测试构建用回环 ::1 扮演（testnet_on.go）。
	PublicIPv6 func() (netip.Addr, bool)
	// DirectPort 是公网直连入口的端口：发布构建 direct.Port（47911）；验收测试构建 0（随机，一台机器上跑好几台“电脑”）。
	DirectPort int
	// About 是“关于”页的内容（R-015），入口程序按构建时写进来的版本号、提交哈希组好。
	About about.Info
	// Updater 检查和安装新版本（R-014）。为空时不检查（单元测试）；开发构建有 Updater，但没有发布证书公钥，每次回“不检查”。
	Updater *update.Updater
}

// Node 是一台电脑上的组网服务。
type Node struct {
	o Options

	official    atomic.Bool   // 上次问到的“官方客户端在跑”（node/official.go）
	permResetMu sync.Mutex    // 一次只清一轮失效的隐私授权（hostctl.go resetStalePermissions）
	proxyTun    atomic.Value  // 上次问到的代理软件虚拟网卡名（string，node/official.go）
	sends       fileSends     // 本机正在往会话另一端发的文件：被控时拖去的（R-031）、控制端答应下载的（R-035），node/sendfile.go
	downs       downloads     // 本机被控时后台模式正在下载的控制端文件（R-035，node/fileshelf.go）
	sessionPoke chan struct{} // 会话开始、结束或开关改了，叫醒 watchAirDrop（node/airdrop.go）

	mu       sync.Mutex
	adm      *admission.Machine
	guard    *guard.Guard // 自带锁；持 mu 时可以读它的 Snapshot，反过来不行
	settings config.Settings
	controls map[admission.RequestID]*control // 被控端：还开着的 RequestControl 流
	outgoing map[string]*outgoing             // 控制端：还开着的 Connect，按请求编号（node/session.go）
	hostSubs subs[*ipcpb.HostEvent]           // 后台模式（WatchHost）
	alerts   alerts                           // 掉线和过期提醒的判断状态（notice.go，R-013）
	cmdSubs  subs[*hostctlpb.HostCommand]     // 推流进程（Commands）
	statSubs subs[*peerpb.Status]             // 别的电脑（WatchStatus）
	devSubs  subs[*ipcpb.DeviceList]          // 主界面（WatchDevices）
	acctSubs subs[*ipcpb.Account]             // 主界面（WatchAccount）
	peers    map[string]*peerInfo             // 按节点编号：握手过的电脑
	callers  map[string]string                // 按组网地址：从那里来握手的电脑的安装编号（node/mutual.go）
	silent   map[string]time.Time             // 按节点编号：组网里在线、但没回应握手或状态订阅的，从什么时候起（node/mutual.go）
	banner   *ipcpb.Banner                    // 当前提示条，后台模式重新订阅时补发
	asks     *ipcpb.AskQueue                  // 当前允许弹窗队列，同上
	offers   *ipcpb.FileOffers                // 当前控制端放上来的文件清单（R-035），同上；会话结束清掉
	// hostOffers 是本机被控时后台模式放上的文件编号（R-035 反方向，在本机复制的文件）：控制端只能要这里面的；会话结束清掉
	hostOffers map[string]bool
	console    guard.Console                      // 上次交给准入状态机的控制台状态
	agents     int                                // 订阅着 WatchHost 的后台模式个数（都来自当前控制台会话，见 WatchHost）
	agentsGone time.Time                          // agents 最近一次变成 0 的时间（启动时算作启动那一刻），HostFollowsAgent 用
	pings      map[string]pingResult              // 按节点编号：最近一次 ping（“重新检测”或定时测延迟）的结果
	samples    map[string][]uint32                // 按节点编号：最近一分钟的延迟采样（毫秒，旧的在前），检查器画曲线
	links      linkWatch                          // 到每台电脑的连接方式从什么时候开始（node/linkwatch.go）
	discMu     sync.Mutex                         // 一次只跑一遍发现（Discover）；不和 mu 嵌套着拿
	host       *daemon.Supervisor                 // 守护推流进程；自带锁，持 mu 时可以调它，它回调 hostChanged 时不持自己的锁
	restarts   map[string]bool                    // 已执行的远程重启请求编号：重复送达只重启一次（peer.RemoteRestartRequest）
	displays   []*hostctlpb.Display               // 推流进程回报的显示器（hostctl.ReportDisplays）
	switches   map[string]bool                    // 已执行的切换显示器编号：重复送达只切一次（peer.SwitchDisplayRequest）
	scales     map[string]*scaleAsk               // 改显示缩放，按这次改动的编号（node/displayscale.go）；点一下才一条，不用清
	files      fileCalls                          // 本机被控时控制端要做的文件操作（R-047，node/filecall.go）
	ended      endedLog                           // 被控端：最近结束的会话的原因，控制端断网后来接回时告诉它（R-018）
	clipFrom   admission.RequestID                // 被控端：clipSeq 属于哪次会话
	clipSeq    uint64                             // 被控端：收到的控制端剪贴板最大序号，乱序的旧内容丢掉
	phones     *pairing.Phones                    // 已配对的 iPhone（自带锁）
	pins       []*pinAsk                          // 等主人输 PIN 的 iPhone 配对，旧的在前（node/pairing.go）
	pinWait    map[string]chan string             // 按配对编号：等着推流进程回报结果的 SubmitPairingPin
	records    map[admission.RequestID]openRecord // 建立了、还没结束的会话的连接记录（node/share.go）
	missing    map[admission.PersonID]time.Time   // 节点从组网状态里消失的人和第一次发现的时间，等确认收回分享（share.go）
	hijack     bool                               // 上次推设备列表时本机是不是正被非本人控制（列表只给本机一行，U-10）
	selfBusy   string                             // 上次推设备列表时本机那行写的控制者（selfControlledByLocked）

	// updateNotified 是已经弹过“有新版本”通知的版本号（update.go，R-014）：同一个版本只弹一次
	updateNotified string

	dir         directState            // 被控端：公网直连入口（R-036，node/direct.go）
	directPeers map[string]*tls.Config // 控制端：用连接码连过的地址 → 按证书指纹核对的 TLS（dialPeer 据此不经组网）
}

// control 是被控端一条 RequestControl 流。
type control struct {
	ch     chan *peerpb.ControlUpdate
	addr   string // 控制端组网地址：CancelRequest、EndSession 只认它
	direct bool   // 经公网直连入口来的（R-036）：放行时给公网地址的推流端点
}

// New 返回一台还没开始服务的 Node。
func New(o Options) *Node {
	if o.Peers == nil {
		o.Peers, _ = peercache.Load("")
	}
	if o.Phones == nil {
		o.Phones, _ = pairing.LoadPhones("")
	}
	if o.Always == nil {
		o.Always, _ = trust.LoadAlways("")
	}
	if o.History == nil {
		o.History = history.Open("")
	}
	if o.Protocol == (Version{}) {
		o.Protocol = Version{ProtocolMajor, ProtocolMinor}
	}
	if o.VersionTable == nil {
		o.VersionTable = DefaultVersionTable
	}
	n := &Node{o: o, settings: o.Settings, controls: map[admission.RequestID]*control{}, outgoing: map[string]*outgoing{},
		peers: map[string]*peerInfo{}, pings: map[string]pingResult{}, samples: map[string][]uint32{}, restarts: map[string]bool{}, switches: map[string]bool{},
		scales: map[string]*scaleAsk{},
		phones: o.Phones, pinWait: map[string]chan string{}, records: map[admission.RequestID]openRecord{},
		missing: map[admission.PersonID]time.Time{}}
	n.dir.poke = make(chan struct{}, 1)
	n.sessionPoke = make(chan struct{}, 1)
	if o.HostFollowsAgent {
		// 启动时还没有后台模式：给它 agentGoneGrace 来订阅，到时还没有（用户之前在菜单栏退出过）就停推流进程
		n.agentsGone = o.Clock.Now()
		o.Clock.At(n.agentsGone.Add(agentGoneGrace), n.syncHost)
	}
	var always []admission.PersonID
	for _, p := range o.Always.List() {
		always = append(always, admission.PersonID(p.PersonID))
	}
	n.adm = admission.New(admission.Options{AllowControl: o.Settings.AllowControl, AlwaysAllow: always, NewToken: newToken})
	n.guard = guard.New(o.System)
	if o.LaunchHost != nil {
		n.host = daemon.NewSupervisor(o.Clock, o.LaunchHost, o.Log, n.hostChanged)
	}
	n.SystemChanged() // 开服务前先按设置防睡眠、建防火墙规则，别人一连上来状态就是对的
	n.trimHistory()
	return n
}

// SystemChanged 重读系统状态（登录、锁屏、电源），按设置调整防睡眠和防火墙，控制台变了告诉准入状态机
// （提示条例外，design.md「提示条判定规则」），再把状态推给订阅者。
// 系统状态变化时由 watchSystem 调；验收测试构建在假组网每次下发状态后同步调，应用完才回报（fakenet）。
func (n *Node) SystemChanged() {
	n.mu.Lock()
	s := n.settings
	n.mu.Unlock()
	if err := n.guard.Apply(s, n.ownPeerAddrs()); err != nil {
		n.o.Log.Warn("调整防睡眠或防火墙出错", "err", err)
	}
	// 比较和交给状态机在同一把锁里：两处同时调 SystemChanged 时，状态机看到的顺序和实际变化一致
	n.mu.Lock()
	launch := false
	if c := n.guard.Snapshot().Console; c != n.console {
		// 刚有人登录到屏幕前、还没有后台模式：马上拉一个进来，提示条才赶得上 3 秒补出（D-16）
		launch = n.console == guard.ConsoleNoUser && n.agents == 0
		n.console = c
		n.handleLocked(admission.ConsoleChanged{Console: admissionConsole(c), Now: n.o.Clock.Now()})
	}
	n.mu.Unlock()
	if launch && n.o.LaunchAgent != nil {
		n.o.LaunchAgent()
	}
	n.syncHost()
	n.pushStatus()
}

// agentGoneGrace：HostFollowsAgent 时后台模式都退出这么久才停推流进程。后台模式崩溃后 launchd 几秒内重拉、组网服务启动时
// 后台模式一两秒内来订阅，都不该让推流进程停一下。
const agentGoneGrace = 10 * time.Second

// syncHost 按登录状态暂停或恢复守护：Mac 屏幕前没人登录时推流进程（用户 LaunchAgent）拉不起来，
// 暂停守护，免得把“没人登录”算成失败、标成推流服务异常；有人登录后重新开始守护（R-009、R-011）。
// HostFollowsAgent 时没有后台模式超过 agentGoneGrace 也暂停。
func (n *Node) syncHost() {
	if n.host == nil {
		return
	}
	n.mu.Lock()
	noAgent := n.o.HostFollowsAgent && n.agents == 0 && !n.o.Clock.Now().Before(n.agentsGone.Add(agentGoneGrace))
	n.mu.Unlock()
	if n.guard.Snapshot().WaitingLogin(n.o.OS) || noAgent {
		n.host.Hold()
	} else {
		n.host.Resume()
	}
}

// hostChanged 是守护的回调：推流进程拉起、退出、标异常时把新状态推给别的电脑。
func (n *Node) hostChanged() {
	n.pushStatus()
	if n.o.HostChanged != nil {
		n.o.HostChanged(n.host.PID())
	}
}

// admissionConsole 把 guard 读到的控制台状态换成准入状态机的（两个包互不依赖，各有一份）。
func admissionConsole(c guard.Console) admission.Console {
	switch c {
	case guard.ConsoleLocked:
		return admission.ConsoleLocked
	case guard.ConsoleNoUser:
		return admission.ConsoleNoUser
	}
	return admission.ConsoleDesktop
}

// agentStartGrace：组网服务起来后等这么久还没有后台模式来订阅、屏幕前又有人，就拉一个
// （组网服务崩溃重启后，原来的后台模式一两秒内会重新订阅，不要多拉一个）。
const agentStartGrace = 5 * time.Second

// ensureAgent 组网服务起来时屏幕前已经有人（服务重启、升级）而没有后台模式，就拉一个进来（LaunchAgent）。
func (n *Node) ensureAgent(ctx context.Context) {
	if n.o.LaunchAgent == nil {
		return
	}
	select {
	case <-ctx.Done():
		return
	case <-time.After(agentStartGrace):
	}
	n.mu.Lock()
	need := n.console != guard.ConsoleNoUser && (n.agents == 0 || n.o.AgentRestart)
	n.mu.Unlock()
	if need {
		n.o.LaunchAgent()
	}
}

// watchSystem 跟着系统状态变化（电源插拔、登录注销）调 SystemChanged，直到 ctx 结束。
func (n *Node) watchSystem(ctx context.Context) {
	for {
		ch := n.o.System.Changed()
		select {
		case <-ctx.Done():
			return
		case <-ch:
			n.SystemChanged()
		}
	}
}

// pushStatus 把本机状态推给别的电脑（WatchStatus），并刷新本机设备列表（本机那行的状态）。
func (n *Node) pushStatus() {
	n.mu.Lock()
	n.statSubs.send(n.statusLocked())
	n.mu.Unlock()
	n.pushDevices()
}

// Serve 在三个监听上提供服务，直到 ctx 结束：peer 在组网地址上，ipc、hostctl 在本机通道上。
// 本机通道的来源校验（Win 命名管道对端进程、Mac audit token）由发布构建的监听做，这里不管。
func (n *Node) Serve(ctx context.Context, peerLn, ipcLn, hostLn stdnet.Listener) error {
	errc := make(chan error, 2)
	go func() { errc <- n.ServeLocal(ctx, ipcLn, hostLn) }()
	go func() { errc <- n.ServePeer(ctx, peerLn) }()
	return <-errc
}

// ServeLocal 提供本机的 ipc、hostctl，并开始发现其他电脑，直到 ctx 结束。没登录组网时也要能用（首次向导登录）。
func (n *Node) ServeLocal(ctx context.Context, ipcLn, hostLn stdnet.Listener) error {
	var opts []grpc.ServerOption
	if n.o.LocalCreds != nil {
		opts = append(opts, grpc.Creds(n.o.LocalCreds))
	}
	ipcSrv, hostSrv := grpc.NewServer(opts...), grpc.NewServer(opts...)
	ipcpb.RegisterMeridianDeskServer(ipcSrv, &ipcServer{n: n})
	hostctlpb.RegisterHostCtlServer(hostSrv, &hostServer{n: n})
	go n.discover(ctx)
	go n.watchOfficial(ctx)
	n.startUpdateChecks()
	if n.o.LatencyEvery > 0 {
		go n.sampleLatency(ctx, n.o.LatencyEvery)
	}
	go n.watchSystem(ctx)
	go n.watchStreamPort(ctx)
	go n.ensureAgent(ctx)
	go n.reopenAfterUpdate()
	go n.runDirect(ctx)
	watch, stopWatch := context.WithCancel(ctx)
	restored := make(chan struct{})
	go func() { defer close(restored); n.watchAirDrop(watch) }()
	err := serve(ctx, map[*grpc.Server]stdnet.Listener{ipcSrv: ipcLn, hostSrv: hostLn})
	stopWatch()
	<-restored // 本函数返回后进程就退出：等隔空投送接口还回去再走（R-045）
	return err
}

// ServePeer 在组网地址上提供设备间协议，直到 ctx 结束或监听出错（组网地址变了时调用方关掉旧的、换新的）。
func (n *Node) ServePeer(ctx context.Context, ln stdnet.Listener) error {
	// 对方按 timing.PeerKeepalive 发心跳（dialPeer）；默认策略 5 分钟内超过两次心跳就断连接，要放宽
	srv := grpc.NewServer(grpc.KeepaliveEnforcementPolicy(keepalive.EnforcementPolicy{MinTime: timing.PeerKeepalive / 2}))
	registerPeer(srv, &peerServer{n: n})
	return serve(ctx, map[*grpc.Server]stdnet.Listener{srv: ln})
}

func serve(ctx context.Context, m map[*grpc.Server]stdnet.Listener) error {
	errc := make(chan error, len(m))
	for srv, ln := range m {
		go func() { errc <- srv.Serve(ln) }()
	}
	var err error
	select {
	case <-ctx.Done():
	case err = <-errc:
	}
	for srv := range m {
		srv.Stop()
	}
	if errors.Is(err, grpc.ErrServerStopped) {
		err = nil
	}
	return err
}

// dialPeer 连另一台电脑的设备间协议。传输是组网（WireGuard 已加密），所以 gRPC 本身不加 TLS（peer.proto 开头）。
// more 是这条连接另外要的选项。
func (n *Node) dialPeer(addr string, more ...grpc.DialOption) (*grpc.ClientConn, error) {
	if conn, ok, err := n.directDial(addr); ok { // 用连接码连的那台（R-036）：经公网 TLS
		return conn, err
	}
	return grpc.NewClient("passthrough:///"+addr, append(append(peerDialOptions(), more...),
		grpc.WithTransportCredentials(insecure.NewCredentials()),
		// 只在有流开着时发心跳：会话的 RequestControl 流靠它及时发现断网（R-018）
		grpc.WithKeepaliveParams(keepalive.ClientParameters{Time: timing.PeerKeepalive, Timeout: timing.PeerKeepaliveTimeout}),
		grpc.WithContextDialer(func(ctx context.Context, _ string) (stdnet.Conn, error) {
			return n.o.Net.Dial(ctx, addr, onet.PeerPort)
		}),
	)...)
}

// newToken 生成放行码：128 位随机数（安全设计：放行码不可猜）。
func newToken() admission.GrantToken { return admission.GrantToken(randomID()) }

func randomID() string {
	b := make([]byte, 16)
	if _, err := rand.Read(b); err != nil {
		panic(err) // 系统随机数坏了，不能继续发放行码
	}
	return hex.EncodeToString(b)
}

func hostPort(addr string, port int) string { return stdnet.JoinHostPort(addr, strconv.Itoa(port)) }

// subs 是一组订阅者。发送不阻塞：某个订阅者的缓冲满了说明它卡住了，丢掉它（关掉它的通道），它会重新订阅。
type subs[T any] struct {
	next int
	m    map[int]chan T
}

func (s *subs[T]) add() (int, chan T) {
	if s.m == nil {
		s.m = map[int]chan T{}
	}
	s.next++
	ch := make(chan T, 64)
	s.m[s.next] = ch
	return s.next, ch
}

func (s *subs[T]) remove(id int) {
	if ch, ok := s.m[id]; ok {
		delete(s.m, id)
		close(ch)
	}
}

func (s *subs[T]) send(v T) {
	for id, ch := range s.m {
		select {
		case ch <- v:
		default:
			s.remove(id)
		}
	}
}
