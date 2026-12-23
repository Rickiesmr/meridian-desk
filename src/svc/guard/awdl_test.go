// 串流期间暂停隔空投送接口的规则（R-045，T-R045-7）：什么时候关、系统又打开、中途换了网时怎么办、什么时候一定要还回去。
package guard

import (
	"bytes"
	"errors"
	"log/slog"
	"os"
	"path/filepath"
	"slices"
	"strings"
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
	looks int // 看了几眼接口开着没有
	asks  int // 问了几次走的是不是 Wi-Fi
	log   bytes.Buffer
}

func (f *fakeAWDL) pause(t *testing.T) *awdlPause {
	return &awdlPause{
		isUp:   func() bool { f.mu.Lock(); defer f.mu.Unlock(); f.looks++; return f.up },
		onWifi: func() bool { f.mu.Lock(); defer f.mu.Unlock(); f.asks++; return f.wifi },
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
		mark:      filepath.Join(t.TempDir(), "awdl-paused"),
		every:     2 * time.Millisecond,
		wifiEvery: 20 * time.Millisecond,
		log:       slog.New(slog.NewTextHandler(f, nil)),
	}
}

// Write 收下日志：两个协程都会写，和别的字段共用一把锁。
func (f *fakeAWDL) Write(b []byte) (int, error) {
	f.mu.Lock()
	defer f.mu.Unlock()
	return f.log.Write(b)
}

// logged 数日志里有几行带 s。
func (f *fakeAWDL) logged(s string) int {
	f.mu.Lock()
	defer f.mu.Unlock()
	return strings.Count(f.log.String(), s)
}

// change 改接口或网络的样子，扮演系统和用户。
func (f *fakeAWDL) change(do func()) {
	f.mu.Lock()
	defer f.mu.Unlock()
	do()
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
	f.change(func() { f.up = true })
	waitFor(t, "系统打开后又被关掉", func() bool { up, _, _ := f.state(); return !up })
}

// 系统打开以后，再关时有一次没关成：下一轮接着关，不能当成“系统不让关”就此不管，不然这次会话剩下的时间都开着。
func TestAWDLReclosedAfterOneFailure(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: true}
	p := f.pause(t)
	p.Set(true)
	defer p.Set(false)
	f.change(func() { f.up, f.fail, f.looks = true, errors.New("一时关不了"), 0 })
	// 看到第三眼时，前面至少有一次看到开着、没关成
	waitFor(t, "没关成以后还在看", func() bool { f.mu.Lock(); defer f.mu.Unlock(); return f.looks >= 3 })
	f.change(func() { f.fail = nil })
	waitFor(t, "后来关掉了", func() bool { up, _, _ := f.state(); return !up })
}

// 笔记本插着网线开始远程，中途拔了线走 Wi-Fi：会话自己接着走（R-018），这时要开始暂停；插回网线就还回去。
func TestAWDLFollowsNetworkDuringSession(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: false}
	p := f.pause(t)
	p.Set(true)
	if up, _, _ := f.state(); !up || f.logged("\n") != 0 {
		t.Fatalf("走网线时不动接口，日志也不能说暂停了：up=%v\n%s", up, f.log.String())
	}
	f.change(func() { f.wifi = true })
	waitFor(t, "换到 Wi-Fi 后关掉", func() bool { return f.logged("已暂停隔空投送接口") == 1 })
	if up, _, _ := f.state(); up {
		t.Fatal("日志说暂停了，接口还开着")
	}
	if _, err := os.Stat(p.mark); err != nil {
		t.Fatal("中途关的也要留标记，崩溃后才知道要还：", err)
	}
	f.change(func() { f.wifi = false })
	waitFor(t, "插回网线后还回去", func() bool { return f.logged("已恢复隔空投送接口") == 1 })
	p.Set(false)
	if up, downs, ups := f.state(); !up || downs != 1 || ups != 1 {
		t.Fatalf("应关一次、开一次，最后开着：up=%v downs=%d ups=%d", up, downs, ups)
	}
	if _, err := os.Stat(p.mark); !errors.Is(err, os.ErrNotExist) {
		t.Fatal("还回去以后标记应删掉")
	}
}

// 会话开始那一刻接口正好没开（刚睡醒），过一会儿系统才打开：照样要关，结束后还回去。
func TestAWDLPausedWhenItOpensLater(t *testing.T) {
	f := &fakeAWDL{up: false, wifi: true}
	p := f.pause(t)
	p.Set(true)
	f.change(func() { f.up = true })
	waitFor(t, "后来打开的也关掉", func() bool { up, downs, _ := f.state(); return !up && downs == 1 })
	p.Set(false)
	if up, _, _ := f.state(); !up {
		t.Fatal("系统打开过的，结束后应还回去")
	}
}

// 看接口开没开很便宜，每秒看；问走的是不是 Wi-Fi 要起好几个系统命令，不能跟着每秒问。
func TestAWDLAsksAboutWifiRarely(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: true}
	p := f.pause(t)
	p.wifiEvery = time.Hour
	p.Set(true)
	defer p.Set(false)
	waitFor(t, "看了 20 眼接口", func() bool { f.mu.Lock(); defer f.mu.Unlock(); return f.looks >= 20 })
	f.mu.Lock()
	defer f.mu.Unlock()
	if f.asks != 1 {
		t.Fatalf("还没到时候，问了 %d 次", f.asks)
	}
}

// 中途换到 Wi-Fi 才发现关不掉：记一次日志，不每秒试一遍；结束时没有要还的。
func TestAWDLFailureDuringSessionIsLoggedOnce(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: false, fail: errors.New("系统不让关")}
	p := f.pause(t)
	p.Set(true)
	f.change(func() { f.wifi = true })
	waitFor(t, "记下关不掉", func() bool { return f.logged("系统不让关") == 1 })
	time.Sleep(20 * time.Millisecond)
	if n := f.logged("系统不让关"); n != 1 || f.logged("已暂停") != 0 {
		t.Fatalf("只该记一次关不掉，记了 %d 次：%s", n, f.log.String())
	}
	if err := p.Set(false); err != nil {
		t.Fatal("没关成，结束时没有要还的：", err)
	}
}

// 会话结束时没还成（系统不让开）：下次会话结束再还，不用等组网服务重启。
func TestAWDLRestoreRetriedAfterNextSession(t *testing.T) {
	f := &fakeAWDL{up: true, wifi: true}
	p := f.pause(t)
	p.Set(true)
	f.change(func() { f.fail = errors.New("系统不让开") })
	if err := p.Set(false); err == nil {
		t.Fatal("还不回去应报错")
	}
	f.change(func() { f.fail = nil })
	p.Set(true)
	if err := p.Set(false); err != nil {
		t.Fatal(err)
	}
	if up, _, _ := f.state(); !up {
		t.Fatal("下次会话结束时应还回去")
	}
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

// 崩溃后重启那一下没还成（系统不让开）：接口还关着，下次会话看不到它开过，结束时照样要还。
func TestAWDLRestoredAfterFailedRecover(t *testing.T) {
	f := &fakeAWDL{up: false, wifi: true, fail: errors.New("系统不让开")}
	p := f.pause(t)
	if err := os.WriteFile(p.mark, nil, 0o600); err != nil { // 上次崩溃留下的
		t.Fatal(err)
	}
	if err := p.Recover(); err == nil {
		t.Fatal("还不回去应报错")
	}
	f.change(func() { f.fail = nil })
	p.Set(true)
	if err := p.Set(false); err != nil {
		t.Fatal(err)
	}
	if up, _, _ := f.state(); !up {
		t.Fatal("下次会话结束时应还回去")
	}
	if _, err := os.Stat(p.mark); !errors.Is(err, os.ErrNotExist) {
		t.Fatal("还回去以后标记应删掉")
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
