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
	mark  string
	every time.Duration // 隔多久看一眼系统有没有把接口又打开

	mu   sync.Mutex
	stop chan struct{} // 非空：正按着
	done chan struct{} // 按着的协程退出时关闭
}

// Set 开始（true）或结束（false）暂停。重复调用同一个值没有副作用；上网走网线、接口本来就关着时什么都不动。
func (p *awdlPause) Set(on bool) error {
	p.mu.Lock()
	defer p.mu.Unlock()
	if on == (p.stop != nil) {
		return nil
	}
	if !on {
		p.release()
		return p.restore()
	}
	if !p.onWifi() || !p.isUp() {
		return nil
	}
	// 先写标记再关：反过来的话，关完、写标记之前崩了就没人知道要还
	if err := os.WriteFile(p.mark, nil, 0o600); err != nil {
		return err
	}
	if err := p.set(false); err != nil {
		os.Remove(p.mark)
		return err
	}
	p.stop, p.done = make(chan struct{}), make(chan struct{})
	go p.hold(p.stop, p.done)
	return nil
}

// Recover 在组网服务启动时调：上次串流中崩溃留下标记，就把接口还回去。没有标记时什么都不做。
func (p *awdlPause) Recover() error {
	p.mu.Lock()
	defer p.mu.Unlock()
	if _, err := os.Stat(p.mark); err != nil {
		return nil
	}
	return p.restore()
}

// hold 按住接口：睡眠醒来、有程序要用隔空投送时系统会把它打开，看到开了就再关。
func (p *awdlPause) hold(stop <-chan struct{}, done chan<- struct{}) {
	defer close(done)
	t := time.NewTicker(p.every)
	defer t.Stop()
	for {
		select {
		case <-stop:
			return
		case <-t.C:
			if p.isUp() {
				p.set(false) // 这次没关成，下一轮再试
			}
		}
	}
}

// restore 打开接口并删掉标记；没打开时标记留着，下次启动再还。调用方持有 mu。
func (p *awdlPause) restore() error {
	if err := p.set(true); err != nil {
		return err
	}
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
