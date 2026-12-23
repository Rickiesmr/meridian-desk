// Mac 用 Wi-Fi 远程时，先停掉隔空投送用的网络接口 awdl0，断开后还回去（R-045）。
//
// 为什么：隔空投送、接力、隔空播放共用 awdl0。它忙的时候，无线网卡要轮流去别的信道（149 和 6）找附近的苹果设备，2026-12-22
// 在用户 M1 的系统日志里量到，忙的那几段有两到四成时间不在路由器的信道上；画面的包这时压在路由器里，回来时一起到，就是一顿。
// 它不是一直忙：解锁、连上网、附近有设备时忙几秒到一分半，所以这一项治的是“刚连上那会儿一顿一顿”，不是所有卡顿。
// 路由器换信道躲不开：当时路由器就在 44 信道，网卡照样往 149 和 6 跑。
//
// 放弃的办法：给包标最高优先级（同一天交替测 3 轮，超过 20 毫秒的 ping 占 32/209，不标的占 29/210，没用）；
// 一直关着（用户平时要用隔空投送）。Windows 上串流组件自己开了系统的“媒体流模式”，不用另做。
package guard

import (
	"errors"
	"log/slog"
	"os"
	"strings"
	"sync"
	"time"
)

// awdlPause 在串流期间按住 awdl0 不让它开。平台相关的三个函数由 awdl_darwin.go 给，规则在这里，好在任何系统上测。
type awdlPause struct {
	isUp   func() bool         // 接口此刻开着；没有这个接口时为假
	set    func(up bool) error // 开、关接口
	onWifi func() bool         // 上网走的是不是 Wi-Fi
	// mark 是“接口是我们关的”标记文件。放在重启电脑会清空的目录里：重启后系统自己会打开接口，标记也该跟着没
	mark      string
	every     time.Duration // 隔多久看一眼系统有没有把接口又打开
	wifiEvery time.Duration // 隔多久问一次 onWifi：它要起 scutil 和几个 ipconfig，不能跟着 every 问
	log       *slog.Logger  // 只在真的关了、开了接口时记：查“暂停起没起作用”看的就是这几行

	mu     sync.Mutex
	stop   chan struct{} // 非空：正按着
	done   chan struct{} // 按着的协程退出时关闭
	paused bool          // 接口是我们关的，要还。按着的时候只有 hold 那个协程读写它
}

// Set 开始（true）或结束（false）暂停。重复调用同一个值没有副作用。
// 开始时走的是网线、接口本来就没开，都照样按着：会话中途会换到 Wi-Fi，系统也会过一会儿才打开接口。
func (p *awdlPause) Set(on bool) error {
	p.mu.Lock()
	defer p.mu.Unlock()
	if on == (p.stop != nil) {
		return nil
	}
	if !on {
		p.release()
		if !p.paused {
			return nil
		}
		return p.restore()
	}
	wifi := p.onWifi()
	if err := p.follow(wifi); err != nil {
		return err
	}
	p.stop, p.done = make(chan struct{}), make(chan struct{})
	go p.hold(wifi, p.stop, p.done)
	return nil
}

// Recover 在组网服务启动时调：上次串流中崩溃留下标记，就把接口还回去。没有标记时什么都不做。
func (p *awdlPause) Recover() error {
	p.mu.Lock()
	defer p.mu.Unlock()
	if _, err := os.Stat(p.mark); err != nil {
		return nil
	}
	p.paused = true
	return p.restore()
}

// hold 按住接口，直到 stop 关闭：睡眠醒来、有程序要用隔空投送时系统会把它打开，看到开了就再关；
// 会话中途从网线换到 Wi-Fi 时开始关，换回网线时还回去。
func (p *awdlPause) hold(wifi bool, stop <-chan struct{}, done chan<- struct{}) {
	defer close(done)
	look, ask := time.NewTicker(p.every), time.NewTicker(p.wifiEvery)
	defer look.Stop()
	defer ask.Stop()
	for {
		select {
		case <-stop:
			return
		case <-look.C:
		case <-ask.C:
			wifi = p.onWifi()
		}
		// 关成过的，这次没关成、没还成，下一轮再试；从没关成的就是系统不让，每秒试也没用
		if err := p.follow(wifi); err != nil && !p.paused {
			p.log.Warn("开关不了隔空投送接口，这次会话不再试", "err", err)
			return
		}
	}
}

// follow 让接口跟上现在的网络：走 Wi-Fi 就关，不走了就还。
func (p *awdlPause) follow(wifi bool) error {
	switch {
	case wifi && p.isUp():
		return p.pause()
	case !wifi && p.paused:
		return p.restore()
	}
	return nil
}

// pause 关掉接口，留下标记。
func (p *awdlPause) pause() error {
	// 先写标记再关：反过来的话，关完、写标记之前崩了就没人知道要还
	if err := os.WriteFile(p.mark, nil, 0o600); err != nil {
		return err
	}
	if err := p.set(false); err != nil {
		if !p.paused {
			os.Remove(p.mark)
		}
		return err
	}
	if !p.paused { // 系统打开、我们又关掉的不记：暂停一直算数
		p.log.Info("已暂停隔空投送接口")
	}
	p.paused = true
	return nil
}

// restore 打开接口并删掉标记；没打开时标记和 paused 都留着，下次会话结束或下次启动再还。
func (p *awdlPause) restore() error {
	if err := p.set(true); err != nil {
		return err
	}
	p.paused = false
	p.log.Info("已恢复隔空投送接口")
	if err := os.Remove(p.mark); err != nil && !errors.Is(err, os.ErrNotExist) {
		return err
	}
	return nil
}

// release 停掉按着接口的协程。调用方持有 mu。
func (p *awdlPause) release() {
	close(p.stop)
	<-p.done
	p.stop, p.done = nil, nil
}

// networkInterfaces 从 scutil --nwi 的输出里取正在用的网卡，优先级高的在前（开着 VPN 时虚拟网卡也在里面）。
func networkInterfaces(nwi string) []string {
	for line := range strings.Lines(nwi) {
		if rest, ok := strings.CutPrefix(line, "Network interfaces:"); ok {
			return strings.Fields(rest)
		}
	}
	return nil
}

// interfaceType 从 ipconfig getsummary 的输出里取网卡类型（WiFi、Ethernet……）；VPN 的虚拟网卡没有这一行，返回空。
func interfaceType(summary string) string {
	for line := range strings.Lines(summary) {
		if k, v, ok := strings.Cut(line, ":"); ok && strings.TrimSpace(k) == "InterfaceType" {
			return strings.TrimSpace(v)
		}
	}
	return ""
}
