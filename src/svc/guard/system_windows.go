// Windows 的 guard.System：电源请求防睡眠、GetSystemPowerStatus 读电源、netsh 建只放行组网地址的入站规则（R-003、R-016）。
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

type windowsSystem struct {
	power poller[bool]

	mu        sync.Mutex
	req       syscall.Handle // 防睡眠的电源请求，0 表示还没建
	awake     bool
	fwChecked time.Time
	fwStream  bool
	fwOK      bool
}

// NewSystem 返回本平台的系统实现。组网服务以 SYSTEM 身份运行，防火墙和电源请求都要这个身份。
func NewSystem() System {
	return &windowsSystem{power: poller[bool]{read: acPower, interval: 10 * time.Second}}
}

// ConsoleUser：Win 推流进程在登录界面也在跑（SYSTEM 身份进用户会话），不等登录，恒为真（R-011）。
func (*windowsSystem) ConsoleUser() bool          { return true }
func (*windowsSystem) FileVault() bool            { return false }
func (s *windowsSystem) OnPower() bool            { return acPower() }
func (s *windowsSystem) Changed() <-chan struct{} { return s.power.wait() }

var (
	kernel32              = syscall.NewLazyDLL("kernel32.dll")
	procGetSystemPower    = kernel32.NewProc("GetSystemPowerStatus")
	procPowerCreateReq    = kernel32.NewProc("PowerCreateRequest")
	procPowerSetRequest   = kernel32.NewProc("PowerSetRequest")
	procPowerClearRequest = kernel32.NewProc("PowerClearRequest")
)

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
