// 串流期间暂停隔空投送接口的规则（R-045，T-R045-1）：什么时候关、系统又打开时怎么办、什么时候一定要还回去。
package guard

import (
	"errors"
	"os"
	"path/filepath"
	"slices"
	"sync"
	"testing"
	"time"
)

// fakeAWDL 扮演 Mac 上的 awdl0 接口。
type fakeAWDL struct {
	mu    sync.Mutex
	up    bool
	wifi  bool
	fail  error
	downs int
	ups   int
}

func (f *fakeAWDL) pause(t *testing.T) *awdlPause {
	return &awdlPause{
		isUp:   func() bool { f.mu.Lock(); defer f.mu.Unlock(); return f.up },
		onWifi: func() bool { f.mu.Lock(); defer f.mu.Unlock(); return f.wifi },
		set: func(up bool) error {
			f.mu.Lock()
			defer f.mu.Unlock()
			if f.fail != nil {
				return f.fail
			}
			f.up = up
			if up {
				f.ups++
			} else {
				f.downs++
			}
			return nil
		},
		mark:  filepath.Join(t.TempDir(), "awdl-paused"),
		every: 2 * time.Millisecond,
	}
}

func (f *fakeAWDL) state() (up bool, downs, ups int) {
	f.mu.Lock()
	defer f.mu.Unlock()
	return f.up, f.downs, f.ups
}

func waitFor(t *testing.T, what string, ok func() bool) {
	t.Helper()
	for end := time.Now().Add(2 * time.Second); time.Now().Before(end); time.Sleep(time.Millisecond) {
		if ok() {
			return
		}
	}
	t.Fatal("等不到：" + what)
}

func TestAWDLPausedOnlyWhileStreaming(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: true}
	p := f.pause(t)
	if err := p.Set(true); err != nil {
		t.Fatal(err)
	}
	if up, _, _ := f.state(); up {
		t.Fatal("开始串流后接口应关掉")
	}
	if err := p.Set(false); err != nil {
		t.Fatal(err)
	}
	if up, _, _ := f.state(); !up {
		t.Fatal("串流结束后接口应还回去，否则隔空投送一直用不了")
	}
	if _, err := os.Stat(p.mark); !errors.Is(err, os.ErrNotExist) {
		t.Fatal("还回去以后标记应删掉")
	}
}

// macOS 在别的程序要用隔空投送、睡眠醒来时会自己把接口打开：串流没结束就要再关掉。
func TestAWDLHeldDownWhenSystemReopensIt(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: true}
	p := f.pause(t)
	p.Set(true)
	defer p.Set(false)
	f.mu.Lock()
	f.up = true
	f.mu.Unlock()
	waitFor(t, "系统打开后又被关掉", func() bool { up, _, _ := f.state(); return !up })
}

// 插着网线时画面不走 Wi-Fi，不去动隔空投送。
func TestAWDLUntouchedOnEthernet(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: false}
	p := f.pause(t)
	p.Set(true)
	p.Set(false)
	if up, downs, ups := f.state(); !up || downs+ups != 0 {
		t.Fatalf("走网线时不该动接口：up=%v downs=%d ups=%d", up, downs, ups)
	}
}

// 用户自己早就把接口关了：串流结束也不替他打开。
func TestAWDLStaysDownIfUserTurnedItOff(t *testing.T) {
	f := &fakeAWDL{up: false, wifi: true}
	p := f.pause(t)
	p.Set(true)
	time.Sleep(10 * time.Millisecond)
	p.Set(false)
	if up, _, ups := f.state(); up || ups != 0 {
		t.Fatal("本来就关着的，结束后应保持关着")
	}
}

// crash 扮演组网服务在串流中崩溃：按住接口的协程没了，接口还关着、标记还在。
func (p *awdlPause) crash() {
	p.mu.Lock()
	defer p.mu.Unlock()
	p.release()
}

// 组网服务在串流中崩溃，接口还关着：重启后第一件事是还回去。
func TestAWDLRestoredAfterCrash(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: true}
	p := f.pause(t)
	p.Set(true)
	p.crash()
	if up, _, _ := f.state(); up {
		t.Fatal("这时接口应还关着")
	}
	again := f.pause(t)
	again.mark = p.mark
	if err := again.Recover(); err != nil {
		t.Fatal(err)
	}
	if up, _, _ := f.state(); !up {
		t.Fatal("重启后应还回去")
	}
	if err := again.Recover(); err != nil {
		t.Fatal(err)
	}
	if _, _, ups := f.state(); ups != 1 {
		t.Fatalf("没有标记时不该动接口，打开了 %d 次", ups)
	}
}

func TestAWDLRepeatedCallsAreHarmless(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: true}
	p := f.pause(t)
	for range 3 {
		p.Set(true)
	}
	for range 3 {
		p.Set(false)
	}
	if up, downs, ups := f.state(); !up || downs != 1 || ups != 1 {
		t.Fatalf("重复调用只该关一次、开一次：up=%v downs=%d ups=%d", up, downs, ups)
	}
}

// 关不掉（系统不让）时报出来记日志，不留标记、不反复试。
func TestAWDLFailureIsReported(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: true, fail: errors.New("系统不让关")}
	p := f.pause(t)
	if err := p.Set(true); err == nil {
		t.Fatal("关不掉应报错")
	}
	if _, err := os.Stat(p.mark); !errors.Is(err, os.ErrNotExist) {
		t.Fatal("没关成不该留标记")
	}
	if err := p.Set(false); err != nil {
		t.Fatal("没关成，结束时没有要还的")
	}
}

// 样本取自 macOS 27.2.1（2026-12-22，用户的 M1，地址已换掉）。
func TestReadNetworkInterfaces(t *testing.T) {
	nwi := `Network information

IPv4 network interface information
     en0 : flags      : 0x7 (IPv4,IPv6,DNS)
           address    : 192.0.2.7
           reach      : 0x00000002 (Reachable)

   REACH : flags 0x00000002 (Reachable)

Network interfaces: utun4 en0
`
	if got := networkInterfaces(nwi); !slices.Equal(got, []string{"utun4", "en0"}) {
		t.Fatalf("网卡列表不对：%v", got)
	}
	if got := networkInterfaces(""); got != nil {
		t.Fatalf("没有输出时应为空：%v", got)
	}
	if got := interfaceType("<dictionary> {\n  InterfaceType : WiFi\n  LinkStatusActive : TRUE\n}\n"); got != "WiFi" {
		t.Fatalf("应认出 Wi-Fi：%q", got)
	}
	if got := interfaceType("<dictionary> {\n  Name : utun4\n}\n"); got != "" {
		t.Fatalf("VPN 虚拟网卡没有类型：%q", got)
	}
}
