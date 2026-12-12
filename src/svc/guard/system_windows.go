// Windows 的 guard.System：电源请求防睡眠、GetSystemPowerStatus 读电源、netsh 建只放行组网地址的入站规则（R-003、R-016），
// WTS 读控制台会话是登录界面、锁屏还是普通桌面（R-012 例外，K-05），兜底远程桌面开系统远程桌面、只留自己的窄规则（R-010，K-08）。
package guard

import (
	"fmt"
	"os/exec"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"time"
	"unsafe"

	"golang.org/x/sys/windows/registry"
)

// winState 是轮询的那几项系统状态。
type winState struct {
	power   bool
	console Console
}

type windowsSystem struct {
	poll poller[winState]

	mu        sync.Mutex
	req       syscall.Handle // 防睡眠的电源请求，0 表示还没建
	awake     bool
	fwChecked time.Time
	fw        Firewall // 上次落实的规则：内容变了的规则删掉重建（兜底规则的来源地址随组网变）
	fwOK      bool
	legacyFW  bool // 旧版本（onedesk-*）的规则已经删过
}

// NewSystem 返回本平台的系统实现。组网服务以 SYSTEM 身份运行，防火墙和电源请求都要这个身份。
// 轮询 250 毫秒：解锁后提示条限 1 秒补出（R-012），补出计时从这里发现解锁算起，发现得越晚屏幕上空着越久。
// 两个系统调用都很便宜，不用接服务控制处理器的会话通知。
func NewSystem() System {
	return &windowsSystem{poll: poller[winState]{read: func() winState { return winState{acPower(), console()} },
		interval: 250 * time.Millisecond}}
}

func (*windowsSystem) FileVault() bool            { return false }
func (s *windowsSystem) OnPower() bool            { return acPower() }
func (s *windowsSystem) Console() Console         { return console() }
func (s *windowsSystem) Changed() <-chan struct{} { return s.poll.wait() }

var (
	kernel32              = syscall.NewLazyDLL("kernel32.dll")
	procGetSystemPower    = kernel32.NewProc("GetSystemPowerStatus")
	procPowerCreateReq    = kernel32.NewProc("PowerCreateRequest")
	procPowerSetRequest   = kernel32.NewProc("PowerSetRequest")
	procPowerClearRequest = kernel32.NewProc("PowerClearRequest")
	procActiveConsole     = kernel32.NewProc("WTSGetActiveConsoleSessionId")

	wtsapi32          = syscall.NewLazyDLL("wtsapi32.dll")
	procWTSQuerySess  = wtsapi32.NewProc("WTSQuerySessionInformationW")
	procWTSFreeMemory = wtsapi32.NewProc("WTSFreeMemory")
)

// wtsInfoEx 是 WTSINFOEXW（Level 1）的前半段，到 DomainName 为止；后面的时间和计数用不到。
// Level 后面有 4 字节填充：联合体里有 LARGE_INTEGER，按 8 字节对齐。
type wtsInfoEx struct {
	Level          uint32
	_              uint32
	SessionID      uint32
	SessionState   uint32
	SessionFlags   int32 // WTS_SESSIONSTATE_LOCK = 0，UNLOCK = 1，UNKNOWN = -1
	WinStationName [33]uint16
	UserName       [21]uint16
	DomainName     [18]uint16
}

// console 读控制台会话（design.md「提示条判定规则」第 1 条）：没有控制台会话或会话里没人登录是登录界面，
// 会话标记为锁定是锁屏。读失败按普通桌面算（要等提示条，不会跳过）。
// UAC 安全桌面这里判断不了：输入桌面按会话分开，会话 0 里的服务看不到控制台会话的。那时提示条窗口还在，
// 只是被安全桌面盖住，离开后自己就回来了，没有“补出”这一步（evidence.md 记了要真机验的 T-R012-4）。
func console() Console {
	sid, _, _ := procActiveConsole.Call()
	if uint32(sid) == 0xFFFFFFFF {
		return ConsoleNoUser // 正在切换会话，屏幕前是登录界面
	}
	const wtsSessionInfoEx = 25
	var buf *wtsInfoEx
	var n uint32
	if r, _, _ := procWTSQuerySess.Call(0, sid, wtsSessionInfoEx, uintptr(unsafe.Pointer(&buf)), uintptr(unsafe.Pointer(&n))); r == 0 {
		return ConsoleDesktop
	}
	defer procWTSFreeMemory.Call(uintptr(unsafe.Pointer(buf)))
	switch {
	case buf.Level != 1 || n < uint32(unsafe.Sizeof(*buf)):
		return ConsoleDesktop
	case buf.UserName[0] == 0:
		return ConsoleNoUser
	case buf.SessionFlags == 0:
		return ConsoleLocked
	}
	return ConsoleDesktop
}

// acPower 读 GetSystemPowerStatus 的 ACLineStatus：0 用电池，1 接着电源，255 未知（台式机常见）按接着电源算。
func acPower() bool {
	var st struct {
		ACLineStatus, BatteryFlag, BatteryLifePercent, SystemStatusFlag byte
		BatteryLifeTime, BatteryFullLifeTime                            uint32
	}
	if r, _, _ := procGetSystemPower.Call(uintptr(unsafe.Pointer(&st))); r == 0 {
		return true
	}
	return st.ACLineStatus != 0
}

// KeepAwake 用电源请求 PowerRequestSystemRequired（服务里该用的方式，powercfg /requests 能看到原因）。
// 只防系统睡眠，不防关屏：被控端黑屏不影响推流（Sunshine 采集不依赖显示器亮着）。
func (s *windowsSystem) KeepAwake(on bool) error {
	s.mu.Lock()
	defer s.mu.Unlock()
	if on == s.awake {
		return nil
	}
	if s.req == 0 {
		reason, _ := syscall.UTF16PtrFromString("一体远控：允许被控，接着电源时保持可连（R-016）")
		// REASON_CONTEXT：Version、Flags（POWER_REQUEST_CONTEXT_SIMPLE_STRING = 1）、联合体（这里只用简单字符串）
		ctx := struct {
			Version, Flags uint32
			Reason         uintptr
			_              [2]uintptr
		}{Flags: 1, Reason: uintptr(unsafe.Pointer(reason))}
		h, _, err := procPowerCreateReq.Call(uintptr(unsafe.Pointer(&ctx)))
		if syscall.Handle(h) == syscall.InvalidHandle {
			return fmt.Errorf("PowerCreateRequest：%w", err)
		}
		s.req = syscall.Handle(h)
	}
	const powerRequestSystemRequired = 1
	proc := procPowerClearRequest
	if on {
		proc = procPowerSetRequest
	}
	if r, _, err := proc.Call(uintptr(s.req), powerRequestSystemRequired); r == 0 {
		return fmt.Errorf("设置电源请求：%w", err)
	}
	s.awake = on
	return nil
}

// ourRules 是本软件会建的全部规则名：want 里没有的就删掉（关了允许被控撤推流端口、关了兜底撤 3389）。
var ourRules = []string{RulePeer, RuleStreamTCP, RuleStreamUDP, RuleFallbackTCP, RuleDirectTCP, RuleDirectStreamTCP, RuleDirectStreamUDP}

// Firewall 用 netsh 建、删入站规则。规则名只用英文：netsh 的输出随系统语言变，这里只看退出码。
// 组网服务启动后第一次调用时 s.fw 是空的，所有规则删掉重建：上次运行留下的兜底规则可能放行着已经不是本人的电脑。
func (s *windowsSystem) Firewall(want Firewall) (bool, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if want.Equal(s.fw) && s.fwOK && time.Since(s.fwChecked) < firewallRecheck {
		return true, nil
	}
	prev := s.fw
	s.fw, s.fwChecked, s.fwOK = want, time.Now(), false
	if want.FallbackService {
		if err := enableRemoteDesktop(); err != nil {
			return false, err
		}
	}
	if !s.legacyFW {
		for _, name := range LegacyRules(ourRules) {
			if err := removeRule(name); err != nil {
				return false, err
			}
		}
		s.legacyFW = true
	}
	for _, name := range ourRules {
		r, ok := want.Rule(name)
		var err error
		if ok {
			old, had := prev.Rule(name)
			err = ensureRule(r, !had || !old.Equal(r))
		} else {
			err = removeRule(name)
		}
		if err != nil {
			return false, err
		}
	}
	s.fwOK = true
	return true, nil
}

// ensureRule 确保规则在；recreate 为真时（内容变了）先删再建。netsh 没有“改来源地址”的可靠办法，删了重建最简单。
func ensureRule(r Rule, recreate bool) error {
	if recreate {
		if err := removeRule(r.Name); err != nil {
			return err
		}
	} else if netsh("show", "rule", "name="+r.Name) == nil {
		return nil
	}
	ps := make([]string, len(r.Ports))
	for i, p := range r.Ports {
		ps[i] = strconv.Itoa(p)
	}
	return netsh("add", "rule", "name="+r.Name, "dir=in", "action=allow", "protocol="+r.Proto,
		"localport="+strings.Join(ps, ","), "remoteip="+strings.Join(r.From, ","), "profile=any", "enable=yes")
}

// remoteDesktopGroup 是系统自带“远程桌面”入站规则组的不随语言变的名字（显示名随系统语言变）。
// 这组规则默认对任何地址开放 3389，开兜底时停用它，只留我们只放行本人其他电脑的那条（威胁表“兜底远程桌面端口”一行，评审 G11）。
const remoteDesktopGroup = "@FirewallAPI.dll,-28752"

// enableRemoteDesktop 打开系统远程桌面（等于“设置 → 系统 → 远程桌面”打开），并停用系统自带的规则组。
// 关兜底时不把系统远程桌面关回去：用户可能本来就开着；我们的窄规则撤掉、系统规则组停着，3389 从外面就连不上了
// （已知问题：用户原来自己用系统规则组连远程桌面的，开过一次兜底后要自己把规则组打开，PROJECT_SNAPSHOT 第 7 节）。
func enableRemoteDesktop() error {
	k, err := registry.OpenKey(registry.LOCAL_MACHINE, `SYSTEM\CurrentControlSet\Control\Terminal Server`, registry.SET_VALUE)
	if err != nil {
		return fmt.Errorf("打开远程桌面设置：%w", err)
	}
	defer k.Close()
	if err := k.SetDWordValue("fDenyTSConnections", 0); err != nil {
		return fmt.Errorf("打开远程桌面：%w", err)
	}
	cmd := exec.Command("powershell", "-NoProfile", "-NonInteractive", "-Command",
		"Disable-NetFirewallRule -Group '"+remoteDesktopGroup+"'")
	cmd.SysProcAttr = &syscall.SysProcAttr{HideWindow: true}
	if out, err := cmd.CombinedOutput(); err != nil {
		return fmt.Errorf("停用系统远程桌面规则组：%w（%s）", err, strings.TrimSpace(string(out)))
	}
	return nil
}

// Edition 读注册表 EditionID：Core 开头的是家庭版（Core、CoreN、CoreSingleLanguage、CoreCountrySpecific），没有远程桌面服务；
// 其余（专业版、企业版、教育版、专业工作站版）都有。读不出来按专业版：兜底开不起来时用户在设置页看得到，不会悄悄挡掉能用的。
func (*windowsSystem) Edition() string {
	k, err := registry.OpenKey(registry.LOCAL_MACHINE, `SOFTWARE\Microsoft\Windows NT\CurrentVersion`, registry.QUERY_VALUE)
	if err != nil {
		return EditionWinPro
	}
	defer k.Close()
	if id, _, err := k.GetStringValue("EditionID"); err == nil && strings.HasPrefix(id, "Core") {
		return EditionWinHome
	}
	return EditionWinPro
}

func removeRule(name string) error {
	if netsh("show", "rule", "name="+name) != nil {
		return nil // 本来就没有
	}
	return netsh("delete", "rule", "name="+name)
}

func netsh(args ...string) error {
	cmd := exec.Command("netsh", append([]string{"advfirewall", "firewall"}, args...)...)
	cmd.SysProcAttr = &syscall.SysProcAttr{HideWindow: true}
	if out, err := cmd.CombinedOutput(); err != nil {
		return fmt.Errorf("netsh %s：%w（%s）", strings.Join(args[:2], " "), err, strings.TrimSpace(string(out)))
	}
	return nil
}
