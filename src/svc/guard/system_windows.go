// Windows 的 guard.System：电源请求防睡眠、GetSystemPowerStatus 读电源、netsh 建只放行组网地址的入站规则（R-003、R-016），
// WTS 读控制台会话是登录界面、锁屏还是普通桌面（R-012 例外，K-05）。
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
)

// 推流端口：Sunshine 以 47989 为基准的固定偏移（HTTPS -5、HTTP 0、RTSP +21；视频 +9、控制 +10、音频 +11、麦克风 +13）。
// 网页管理端口（+1）不放行：我们不用 Sunshine 的网页配置。
var (
	streamTCP = []int{47984, 47989, 48010}
	streamUDP = []int{47998, 47999, 48000, 48002}
)

// tailnetRange 是组网地址段：规则只放行它（design.md「安全」：推流、设备间协议只对组网开放）。
const tailnetRange = "100.64.0.0/10"

// firewallRecheck：规则在的话多久再核对一次（design.md「安全」每 60 秒校验；系统升级、别的软件可能删掉）。
const firewallRecheck = 60 * time.Second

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
	fwStream  bool
	fwOK      bool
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

// Firewall 用 netsh 建、删入站规则。规则名只用英文：netsh 的输出随系统语言变，这里只看退出码。
func (s *windowsSystem) Firewall(stream bool) (bool, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if stream == s.fwStream && s.fwOK && time.Since(s.fwChecked) < firewallRecheck {
		return true, nil
	}
	s.fwStream, s.fwChecked, s.fwOK = stream, time.Now(), false
	if err := ensureRule("onedesk-peer-tcp", "TCP", []int{47910}); err != nil {
		return false, err
	}
	for _, r := range []struct {
		name, proto string
		ports       []int
	}{{"onedesk-stream-tcp", "TCP", streamTCP}, {"onedesk-stream-udp", "UDP", streamUDP}} {
		var err error
		if stream {
			err = ensureRule(r.name, r.proto, r.ports)
		} else {
			err = removeRule(r.name)
		}
		if err != nil {
			return false, err
		}
	}
	s.fwOK = true
	return true, nil
}

func ensureRule(name, proto string, ports []int) error {
	if netsh("show", "rule", "name="+name) == nil {
		return nil
	}
	ps := make([]string, len(ports))
	for i, p := range ports {
		ps[i] = strconv.Itoa(p)
	}
	return netsh("add", "rule", "name="+name, "dir=in", "action=allow", "protocol="+proto,
		"localport="+strings.Join(ps, ","), "remoteip="+tailnetRange, "profile=any", "enable=yes")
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
