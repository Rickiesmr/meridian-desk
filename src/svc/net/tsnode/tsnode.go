// Package tsnode 在组网服务进程里跑 tailscaled 的引擎（系统网卡模式），并实现 net.Tailnet（ADR 0001 D-S2-3，
// design.md「组网服务的模块」net/）。
//
// 为什么内嵌而不是起一个 tailscaled 子进程：组网服务要在进程内直接读组网状态、做 WhoIs（设备间协议认人），
// 少一个要守护、要校验身份的本机通道。为什么用系统网卡而不是 tsnet：系统自带远程桌面（R-010）要能连到 100.x（ADR E1）。
//
// 启动步骤照抄 upstream/tailscale/cmd/tailscaled/tailscaled.go 的 run → getLocalBackend → tryEngine（v1.106.4，BSD-3），
// 去掉了我们用不到的：日志上传、调试服务、配置文件、出站代理、用户态网络、Synology、TPM。
// 不开 tailscaled 自己的 LocalAPI 套接字：主界面只经 ipc.proto 和组网服务说话。
package tsnode

import (
	"context"
	"errors"
	"fmt"
	"math/rand/v2"
	stdnet "net"
	"net/netip"
	"path/filepath"
	"runtime"
	"strconv"
	"sync"
	"time"

	"tailscale.com/ipn"
	"tailscale.com/ipn/ipnauth"
	"tailscale.com/ipn/ipnlocal"
	"tailscale.com/ipn/ipnstate"
	"tailscale.com/ipn/store"
	"tailscale.com/net/dns"
	"tailscale.com/net/netmon"
	"tailscale.com/net/netns"
	"tailscale.com/net/tsdial"
	"tailscale.com/net/tstun"
	"tailscale.com/tailcfg"
	"tailscale.com/tsd"
	"tailscale.com/types/logger"
	"tailscale.com/types/logid"
	"tailscale.com/types/netmap"
	"tailscale.com/wgengine"
	"tailscale.com/wgengine/router"
	// 内嵌入口不经过 tailscaled 的 condregister；系统网卡模式需要注册平台路由实现。
	_ "tailscale.com/wgengine/router/osrouter"

	onet "meridiandesk/svc/net"
)

// Options 是启动内嵌 tailscaled 的参数。
type Options struct {
	StateDir string      // 组网状态目录（design.md「文件」：…/meridiandesk/tailscale/，节点密钥在这里，不进日志）
	Logf     logger.Logf // tailscaled 的日志
}

// legacyTunName 是 0.1.33 及以前 Win 上的网卡名，只用来清旧设置。
const legacyTunName = "onedesk"

// TunName 是我们的系统网卡名。Win 不用官方客户端的 “Tailscale”，两者同时装着时网卡不会撞名（D-11）；Mac 由系统分配 utunN。
func TunName() string {
	if runtime.GOOS == "windows" {
		return "MeridianDesk"
	}
	return "utun"
}

// ListenPort 是 WireGuard 的 UDP 端口，和官方客户端一样用 41641（直连靠它，R-008）。
const ListenPort = 41641

// Node 是跑起来的内嵌 tailscaled。
type Node struct {
	lb     *ipnlocal.LocalBackend
	eng    wgengine.Engine // 换端口（Repunch）要直接找引擎：Tailscale 补丁 repunch-port 加的 SetListenPort
	notify onet.Notifier

	mu       sync.Mutex
	loginURL chan string
}

// Start 建网卡、路由、DNS 和 WireGuard 引擎，起 LocalBackend。需要管理员 / root（建系统网卡）。
func Start(ctx context.Context, o Options) (*Node, error) {
	logf := o.Logf
	sys := tsd.NewSystem()
	netMon, err := netmon.New(sys.Bus.Get(), logf)
	if err != nil {
		return nil, fmt.Errorf("netmon.New: %w", err)
	}
	sys.Set(netMon)
	// 上次异常退出时留下的 DNS、路由设置先清掉（照 tailscaled.go run）
	dns.CleanUp(logf, netMon, sys.Bus.Get(), sys.HealthTracker.Get(), TunName())
	router.CleanUp(logf, netMon, TunName())
	if runtime.GOOS == "windows" {
		// 0.1.33 及以前的网卡叫 onedesk（specs/004 R-402）：升级前异常退出留下的 DNS、路由一并清掉
		dns.CleanUp(logf, netMon, sys.Bus.Get(), sys.HealthTracker.Get(), legacyTunName)
		router.CleanUp(logf, netMon, legacyTunName)
	}

	if runtime.GOOS == "windows" {
		// 全隧道 VPN 时 tailscale 默认把套接字绑在“默认路由所在网卡”也就是 VPN 网卡上，我们给组网地址加的
		// 绕行路由就用不上（specs/005）。关掉绑定后套接字按路由表走；我们不用出口节点、不收子网路由，组网网卡上
		// 没有默认路由，不会自己绕回自己。要在建引擎（建套接字）之前关。
		netns.SetEnabled(false)
	}

	// Mac 上开着全隧道 VPN 时改绑 Wi-Fi / 网线；要在建引擎（建套接字）之前先选一次（specs/005 R-506）
	followPhysical(ctx, netMon, logf)

	dialer := &tsdial.Dialer{Logf: logf}
	dialer.SetBus(sys.Bus.Get())
	sys.Set(dialer)
	eng, err := createEngine(ctx, logf, sys)
	if err != nil {
		return nil, err
	}

	st, err := store.New(logf, filepath.Join(o.StateDir, "tailscaled.state"))
	if err != nil {
		return nil, fmt.Errorf("store.New: %w", err)
	}
	sys.Set(st)
	if w, ok := sys.Tun.GetOK(); ok {
		w.Start()
	}
	lb, err := ipnlocal.NewLocalBackend(logf, logid.PublicID{}, sys, 0)
	if err != nil {
		return nil, fmt.Errorf("ipnlocal.NewLocalBackend: %w", err)
	}
	lb.SetVarRoot(o.StateDir)
	if err := lb.Start(ipn.Options{}); err != nil {
		lb.Shutdown()
		return nil, fmt.Errorf("LocalBackend.Start: %w", err)
	}
	if runtime.GOOS == "windows" {
		keepLogin(lb, st, logf)
	}
	n := &Node{lb: lb, eng: eng}
	kick := make(chan struct{}, 1)
	if runtime.GOOS == "windows" {
		go n.runVPNBypass(ctx, o.StateDir, logf, kick)
	}
	go lb.WatchNotifications(ctx, ipn.NotifyInitialState, nil, func(r *ipn.Notify) bool {
		// 这版 tailscale 的通知里不再带网络图，分不出哪条是“网络图变了”：每条都踢一下，
		// 由 runVPNBypass 按 bypassMinGap 合并，对方端点、中继列表变了能马上跟上（specs/005 R-503）
		select {
		case kick <- struct{}{}:
		default:
		}
		if r.BrowseToURL != nil {
			n.mu.Lock()
			if n.loginURL != nil {
				select {
				case n.loginURL <- *r.BrowseToURL:
				default:
				}
			}
			n.mu.Unlock()
		}
		n.notify.Notify() // 状态、网络图、对端变化都可能改设备列表，统一当作“变了”
		return true
	})
	go func() {
		<-ctx.Done()
		lb.Shutdown()
	}()
	return n, nil
}

// createEngine 照 tailscaled.go tryEngine 的系统网卡分支。
func createEngine(ctx context.Context, logf logger.Logf, sys *tsd.System) (wgengine.Engine, error) {
	conf := wgengine.Config{
		ListenPort:    ListenPort,
		NetMon:        sys.NetMon.Get(),
		HealthTracker: sys.HealthTracker.Get(),
		Metrics:       sys.UserMetricsRegistry(),
		Dialer:        sys.Dialer.Get(),
		SetSubsystem:  sys.Set,
		ControlKnobs:  sys.ControlKnobs(),
		EventBus:      sys.Bus.Get(),
	}
	sys.HealthTracker.Get().SetMetricsRegistry(sys.UserMetricsRegistry())
	dev, devName, err := tstun.New(logf, TunName())
	if err != nil {
		tstun.Diagnose(logf, TunName(), err)
		return nil, fmt.Errorf("建组网网卡 %q：%w", TunName(), err)
	}
	conf.Tun = dev
	r, err := router.New(logf, dev, sys.NetMon.Get(), sys.HealthTracker.Get(), sys.Bus.Get())
	if err != nil {
		dev.Close()
		return nil, fmt.Errorf("router.New: %w", err)
	}
	d, err := dns.NewOSConfigurator(logf, sys.HealthTracker.Get(), sys.Bus.Get(), sys.PolicyClientOrDefault(), sys.ControlKnobs(), devName)
	if err != nil {
		dev.Close()
		r.Close()
		return nil, fmt.Errorf("dns.NewOSConfigurator: %w", err)
	}
	conf.DNS, conf.Router = d, keepRoutes(ctx, r, devName, logf) // Mac 上和官方 Tailscale 同时开着也能用，路由丢了自己补（routekeeper.go）
	sys.Set(conf.Router)
	e, err := wgengine.NewUserspaceEngine(logf, conf)
	if err != nil {
		return nil, err
	}
	sys.Set(e)
	sys.NetstackRouter.Set(true) // Win、Mac 上子网路由交给 netstack（照 handleSubnetsInNetstack）；我们不用子网路由
	return e, nil
}

// State 见 net.Tailnet。
func (n *Node) State() onet.State {
	return stateFrom(n.lb.Status(), liveNetMap(n.lb))
}

// stateFrom 把组网引擎的状态换成 onet.State。对方有没有公网 IPv6 要看网络图 nm：引擎状态里的 Addrs 只给本机填，
// 对方的永远是空的——0.1.19～0.1.57 读的就是它，换端口重新打洞（node/repunch.go）因此一次都没触发过（2026-12-30 查出）。
func stateFrom(s *ipnstate.Status, nm *netmap.NetworkMap) onet.State {
	st := onet.State{LoggedIn: s.BackendState == ipn.Running.String(),
		Starting: s.BackendState == ipn.NoState.String() || s.BackendState == ipn.Starting.String()}
	if s.Self == nil || !st.LoggedIn {
		return st
	}
	user := func(id int64) (string, string) {
		for uid, u := range s.User {
			if int64(uid) == id {
				return u.DisplayName, u.LoginName
			}
		}
		return "", ""
	}
	selfID := int64(s.Self.UserID)
	name, login := user(selfID)
	st.LoginName = login
	st.Self = onet.Node{ID: string(s.Self.ID), Name: s.Self.HostName, UserID: strconv.FormatInt(selfID, 10), UserName: name,
		Addr: v4(s.Self.TailscaleIPs), OS: s.Self.OS, Online: true, PublicV6: publicV6(s.Self.Addrs)}
	if s.Self.KeyExpiry != nil {
		st.KeyExpiry = *s.Self.KeyExpiry
	}
	v6 := peersWithPublicV6(nm)
	for _, p := range s.Peer {
		uid := int64(p.UserID)
		pn, _ := user(uid)
		st.Peers = append(st.Peers, onet.Node{ID: string(p.ID), Name: p.HostName, UserID: strconv.FormatInt(uid, 10), UserName: pn,
			Addr: v4(p.TailscaleIPs), OS: p.OS, Online: p.Online,
			// “分享给我的”：别人账号的节点出现在我的组网里。ShareeNode 是反方向——我把本机分享给别人后，
			// 对方的节点为了能连进来也出现在我的网络图里，那些不算。字段选择等实验 E8 在两个账号上确认
			Shared: uid != selfID && !p.ShareeNode,
			Sharee: uid != selfID && p.ShareeNode,
			Direct: p.CurAddr != "", Relay: p.Relay, PublicV6: v6[p.ID]})
	}
	return st
}

// peersWithPublicV6 是网络图里公布了公网 IPv6 直连地址的电脑，按节点编号。
func peersWithPublicV6(nm *netmap.NetworkMap) map[tailcfg.StableNodeID]bool {
	out := map[tailcfg.StableNodeID]bool{}
	if nm == nil {
		return out
	}
	for _, p := range nm.Peers {
		var addrs []string
		for _, ep := range p.Endpoints().All() {
			addrs = append(addrs, ep.String())
		}
		if publicV6(addrs) {
			out[p.StableID()] = true
		}
	}
	return out
}

// publicV6 看对外公布的直连地址（ip:port）里有没有公网 IPv6：全球单播、不是 fc00::/7、不是 IPv4 映射。
func publicV6(addrs []string) bool {
	for _, s := range addrs {
		ap, err := netip.ParseAddrPort(s)
		if err != nil {
			continue
		}
		a := ap.Addr()
		if a.Is6() && !a.Is4In6() && a.IsGlobalUnicast() && !a.IsPrivate() {
			return true
		}
	}
	return false
}

// Repunch 见 net.Tailnet：在 49152～65535 里挑一个和现在、和 41641 都不同的端口交给引擎（补丁 repunch-port 让它在之后的
// 重新配置里保持住）。挑的端口被占时 magicsock 自己退到系统给的随机端口，返回的是实际绑上的端口。
func (n *Node) Repunch() (uint16, error) {
	e, ok := n.eng.(interface{ SetListenPort(uint16) })
	if !ok {
		return 0, errors.New("组网引擎不支持换端口（缺 Tailscale 补丁 repunch-port）")
	}
	cur := n.lb.MagicConn().LocalPort()
	port := cur
	for port == cur || port == ListenPort {
		port = uint16(49152 + rand.IntN(16384))
	}
	e.SetListenPort(port)
	return n.lb.MagicConn().LocalPort(), nil
}

func v4(ips []netip.Addr) string {
	for _, ip := range ips {
		if ip.Is4() {
			return ip.String()
		}
	}
	return ""
}

// Ping 见 net.Tailnet：disco ping 只在组网层走，不需要对方开任何端口，顺带触发一次直连探测（R-008“重新检测”）。
func (n *Node) Ping(ctx context.Context, addr string) (onet.PingResult, error) {
	ip, err := netip.ParseAddr(addr)
	if err != nil {
		return onet.PingResult{}, err
	}
	r, err := n.lb.Ping(ctx, ip, tailcfg.PingDisco, 0)
	if err != nil {
		return onet.PingResult{}, err
	}
	if r.Err != "" {
		return onet.PingResult{}, errors.New(r.Err)
	}
	return onet.PingResult{Direct: r.Endpoint != "", Relay: r.DERPRegionCode,
		Latency: time.Duration(r.LatencySeconds * float64(time.Second))}, nil
}

// Changed 见 net.Tailnet。
func (n *Node) Changed() <-chan struct{} { return n.notify.Wait() }

// WhoIs 见 net.Tailnet。设备间协议靠它认人（单向门 U-3），只信 tailscaled 的网络图。
func (n *Node) WhoIs(addr string) (onet.Who, error) {
	ip, err := netip.ParseAddr(addr)
	if err != nil {
		return onet.Who{}, err
	}
	node, u, ok := n.lb.WhoIs("tcp", netip.AddrPortFrom(ip, 0))
	if !ok {
		return onet.Who{}, errors.New("组网里没有这个地址")
	}
	return onet.Who{UserID: strconv.FormatInt(int64(u.ID), 10), UserName: u.DisplayName, UserLogin: u.LoginName,
		NodeID: string(node.StableID()), NodeName: node.Hostinfo().Hostname()}, nil
}

// Listen 在本机组网地址上监听（系统网卡模式，普通 TCP 即可）。只绑组网地址，不监听 0.0.0.0（tools/check/listen_addr.py）。
func (n *Node) Listen(port int) (stdnet.Listener, error) {
	addr := n.State().Self.Addr
	if addr == "" {
		return nil, errors.New("还没有组网地址")
	}
	return stdnet.Listen("tcp", stdnet.JoinHostPort(addr, strconv.Itoa(port)))
}

// Dial 连另一个节点的组网地址（走系统网卡）。
func (n *Node) Dial(ctx context.Context, addr string, port int) (stdnet.Conn, error) {
	var d stdnet.Dialer
	return d.DialContext(ctx, "tcp", stdnet.JoinHostPort(addr, strconv.Itoa(port)))
}

// SetName 见 net.Tailnet：等于 tailscale set --hostname，存进 tailscaled 的偏好（重启后还在），随 Hostinfo 报给协调服务器。
func (n *Node) SetName(_ context.Context, name string) error {
	_, err := n.lb.EditPrefs(&ipn.MaskedPrefs{Prefs: ipn.Prefs{Hostname: name}, HostnameSet: true})
	if err == nil {
		n.notify.Notify() // 本机名字马上变；别的节点等协调服务器推新的网络图
	}
	return err
}

// Logout 见 net.Tailnet：等于 tailscale logout。LocalBackend.Logout 会删掉当前账号（profile），
// 所以组网服务重启后 keepLogin 找不到“上次的账号”，不会悄悄登回去。
func (n *Node) Logout(ctx context.Context) error {
	err := n.lb.Logout(ctx, ipnauth.Self)
	n.notify.Notify()
	return err
}

// Login 打开组网并开始交互式登录，等 tailscaled 给出登录地址。
func (n *Node) Login(ctx context.Context) (string, error) {
	ch := make(chan string, 1)
	n.mu.Lock()
	n.loginURL = ch
	n.mu.Unlock()
	defer func() { n.mu.Lock(); n.loginURL = nil; n.mu.Unlock() }()
	// ForceDaemon：登录成功、账号存下时一并记成“启动时就用它”（见 keepLogin）
	if _, err := n.lb.EditPrefs(&ipn.MaskedPrefs{Prefs: ipn.Prefs{WantRunning: true, ForceDaemon: runtime.GOOS == "windows"},
		WantRunningSet: true, ForceDaemonSet: runtime.GOOS == "windows"}); err != nil {
		return "", err
	}
	if err := n.lb.StartLoginInteractive(ctx); err != nil {
		return "", err
	}
	select {
	case u := <-ch:
		return u, nil
	case <-ctx.Done():
		return "", ctx.Err()
	}
}

// loginBackend 是 keepLogin 用到的那几个 LocalBackend 方法，单独拎出来好在测试里换成假的。
type loginBackend interface {
	CurrentProfile() ipn.LoginProfileView
	ListProfiles() []ipn.LoginProfileView
	SwitchProfile(ipn.ProfileID) error
	Prefs() ipn.PrefsView
	EditPrefs(*ipn.MaskedPrefs) (ipn.PrefsView, error)
}

// keepLogin 让 Windows 上的组网服务重启后还是登录着的。
//
// 内置 Tailscale 在 Windows 上只有“无人值守模式”（Prefs.ForceDaemon）开着时，启动才用上次的账号（ipnlocal/profiles.go
// readAutoStartKey 读 server-mode-start-key，不开时每存一次设置就把它清空）；官方客户端靠图形界面连上后切到那个 Windows
// 用户的账号，我们的组网服务以 SYSTEM 跑、没有这一步。结果每次组网服务重启（升级、重启电脑、托盘或远程「重启」）都回到
// “要登录”，重启电脑后在 Windows 登录界面也连不进来（R-011）。用户 2026-12-11 远程重启后发现要重新登录才查出来。
//
// 做法：启动时还是没存过的空账号，就切回上次用的那个（_current-profile：空账号不写它，所以还指着上次登录的）；再把无人值守
// 打开，以后启动直接用。ForceDaemon 别的作用只管官方客户端多个 Windows 用户连 LocalAPI，我们不开 LocalAPI。
func keepLogin(lb loginBackend, st ipn.StateStore, logf logger.Logf) {
	if lb.CurrentProfile().Key() == "" {
		last, err := st.ReadState(ipn.CurrentProfileStateKey)
		if err == nil && len(last) > 0 {
			for _, p := range lb.ListProfiles() {
				if string(p.Key()) != string(last) {
					continue
				}
				if err := lb.SwitchProfile(p.ID()); err != nil {
					logf("meridiandesk: 沿用上次的组网登录失败: %v", err)
				} else {
					logf("meridiandesk: 沿用上次的组网登录")
				}
				break
			}
		}
	}
	if lb.CurrentProfile().Key() == "" || lb.Prefs().ForceDaemon() {
		return
	}
	if _, err := lb.EditPrefs(&ipn.MaskedPrefs{Prefs: ipn.Prefs{ForceDaemon: true}, ForceDaemonSet: true}); err != nil {
		logf("meridiandesk: 打开无人值守失败，重启后要重新登录: %v", err)
		return
	}
	logf("meridiandesk: 打开无人值守，重启后沿用登录")
}
