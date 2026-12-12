// Package guard 管被控端“随时连得上”要的系统条件（design.md「组网服务的模块」guard/，K-03）：
// 防睡眠（R-016）、Win 防火墙放行（R-003）、系统权限清单（R-003）、Mac 等待本机登录（R-011）、
// 控制台此刻能不能画出提示条（锁屏、登录界面，R-012 例外，K-05）。
//
// 规则在这里（纯函数 + 一个记状态的 Guard），碰操作系统的部分在 System 接口后面：发布构建按平台实现
// （system_windows.go、system_darwin.go），验收测试构建由假组网模拟（net/fakenet），所以两种构建用同一套规则。
// 兜底远程桌面的防火墙规则（R-010）在 K-08 加进来。
package guard

import (
	"errors"
	"sync"

	"meridiandesk/svc/config"
)

// System 是 guard 对操作系统的全部依赖。读状态的方法要快（实现自己缓存），Guard 会在持锁时读。
type System interface {
	// Console：控制台会话此刻的样子（design.md「提示条判定规则」第 1 条，只由这里用系统 API 判定）。
	// 读不出来时返回 ConsoleDesktop：当成普通桌面就要等提示条，宁可连不上也不跳过提示条（单向门 U-4）。
	Console() Console
	// FileVault：Mac 开了 FileVault（重启后要本机解锁，控制端列表据此提示，R-011）。Win 恒为假。
	FileVault() bool
	// OnPower：接着电源。台式机、读不出来时为真（宁可多防一次睡眠，也不让被控端睡着）。
	OnPower() bool
	// KeepAwake 持有（true）或放下（false）“系统不睡眠”声明。重复调用同一个值不应出错。
	KeepAwake(on bool) error
	// Edition：系统版本类别（EditionMac / EditionWinPro / EditionWinHome），兜底矩阵要用（R-010）。读不出来时按专业版。
	Edition() string
	// Firewall 让系统防火墙和兜底远程桌面服务成为 want 的样子（FirewallFor 算出），want 里没有的本软件规则撤掉。
	// 返回要的规则是否都在。Mac 推流和设备间协议只在组网网卡上监听，只落实兜底那条（pf）。
	Firewall(want Firewall) (bool, error)
	// Changed 返回一个通道，上面几项（登录、电源）下次可能变化时关闭。
	Changed() <-chan struct{}
}

// Console 是控制台会话此刻的样子。
type Console int

const (
	ConsoleDesktop Console = iota // 普通桌面：提示条画得出来
	ConsoleLocked                 // 锁屏：用户还登录着，后台模式还在，只是画不到屏幕上
	ConsoleNoUser                 // 登录界面：没人登录。Mac 推流进程是用户 LaunchAgent，这时推不了流（R-011）
)

// HostPermissions 是 Mac 推流进程回报的权限（hostctl.ReportPermissions）。
type HostPermissions struct {
	ScreenRecording bool
	Accessibility   bool
}

// Permission 是设置页权限清单里的一项。Name 就是界面上显示的字（ipc.Permission.name，验收测试按它精确匹配）。
type Permission struct {
	Name    string
	Granted bool
}

// Permissions 是这台电脑「允许被控」要的系统权限清单（R-003：Mac 屏幕录制、辅助功能；Win 防火墙）。
// host 为 nil 表示 Mac 推流进程还没回报过（没登录、还没起来），按都没授权算。
func Permissions(os string, host *HostPermissions, firewallOK bool) []Permission {
	switch os {
	case "mac":
		var h HostPermissions
		if host != nil {
			h = *host
		}
		return []Permission{{"屏幕录制", h.ScreenRecording}, {"辅助功能", h.Accessibility}}
	case "win":
		return []Permission{{"防火墙", firewallOK}}
	}
	return nil
}

// AllGranted：清单里每一项都已授权。
func AllGranted(ps []Permission) bool {
	for _, p := range ps {
		if !p.Granted {
			return false
		}
	}
	return true
}

// WantAwake：开着「允许被控」和「接着电源时不睡眠」、并且接着电源时才防睡眠。
// 用电池时不防：R-016 只承诺接着电源，用电池时还防睡眠会把笔记本耗光。
func WantAwake(s config.Settings, onPower bool) bool {
	return s.AllowControl && s.NoSleepOnPower && onPower
}

// Snapshot 是某一刻的系统状态，给别的模块读（不持有 Guard 的锁）。
type Snapshot struct {
	Console     Console
	ConsoleUser bool // Console 不是 ConsoleNoUser
	FileVault   bool
	OnPower     bool
	FirewallOK  bool
	Firewall    Firewall // 最近一次要求系统落实的规则
	Edition     string
	Awake       bool // 当前持有防睡眠声明
	Host        *HostPermissions
}

// Guard 按设置和系统状态调整防睡眠、防火墙，并记下推流进程回报的权限。并发安全。
type Guard struct {
	sys System

	mu   sync.Mutex
	snap Snapshot
}

// New 返回还没应用过设置的 Guard；调用方随后调 Apply。
func New(sys System) *Guard { return &Guard{sys: sys} }

// System 返回底下的操作系统接口（调用方订阅 Changed 用）。
func (g *Guard) System() System { return g.sys }

// Apply 重读系统状态，并按设置调整防睡眠和防火墙。设置变了、系统状态变了（Changed）、组网里本人的电脑变了都调一次。
// ownPeers 是本人其他电脑的组网地址：兜底远程桌面端口只放行它们（单向门 U-5）。
// 出错时其余项照样调整，返回合并的错误给调用方记日志；状态里如实反映（比如防火墙没建成，清单里就是没授权）。
func (g *Guard) Apply(s config.Settings, ownPeers []string) error {
	g.mu.Lock()
	defer g.mu.Unlock()
	g.snap.Console = g.sys.Console()
	g.snap.ConsoleUser = g.snap.Console != ConsoleNoUser
	g.snap.FileVault = g.sys.FileVault()
	g.snap.OnPower = g.sys.OnPower()
	g.snap.Edition = g.sys.Edition()
	var errs []error
	want := WantAwake(s, g.snap.OnPower)
	if err := g.sys.KeepAwake(want); err != nil {
		errs = append(errs, err)
	} else {
		g.snap.Awake = want
	}
	g.snap.Firewall = FirewallFor(g.snap.Edition, s, ownPeers)
	ok, err := g.sys.Firewall(g.snap.Firewall)
	if err != nil {
		errs = append(errs, err)
	}
	g.snap.FirewallOK = ok
	return errors.Join(errs...)
}

// SetHost 记下推流进程回报的权限，返回是否有变化（有变化时调用方要推状态）。
func (g *Guard) SetHost(p HostPermissions) bool {
	g.mu.Lock()
	defer g.mu.Unlock()
	changed := g.snap.Host == nil || *g.snap.Host != p
	g.snap.Host = &p
	return changed
}

// Snapshot 返回当前状态的副本。
func (g *Guard) Snapshot() Snapshot {
	g.mu.Lock()
	defer g.mu.Unlock()
	s := g.snap
	if s.Host != nil {
		h := *s.Host
		s.Host = &h
	}
	return s
}

// WaitingLogin：Mac 重启后还没人登录，推流要等登录（R-011，peer.HostState WAITING_LOGIN）。Win 推流进程在登录界面也在跑，不等。
func (s Snapshot) WaitingLogin(os string) bool { return os == "mac" && !s.ConsoleUser }

// Permissions 是这台电脑此刻的权限清单。
func (s Snapshot) Permissions(os string) []Permission { return Permissions(os, s.Host, s.FirewallOK) }
