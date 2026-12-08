// 平台实现共用的轮询器：把“定时读系统状态”变成 System.Changed 的通知（guard 包注释）。
package guard

import (
	"context"
	"sync"
	"time"
)

// poller 帮平台实现做 Changed：定时读一次 read()，结果和上次不同就通知等待者。
// 用轮询不用系统通知：Win 服务收电源通知要接服务控制处理器，Mac 要 IOKit（cgo）；几秒的延迟对防睡眠和登录状态够用。
type poller[T comparable] struct {
	read     func() T
	interval time.Duration

	once sync.Once
	mu   sync.Mutex
	last T
	ch   chan struct{}
}

// wait 返回下次变化时关闭的通道；第一次调用时开始轮询（随进程一直跑）。
func (p *poller[T]) wait() <-chan struct{} {
	p.once.Do(func() {
		p.last = p.read()
		go p.loop(context.Background())
	})
	p.mu.Lock()
	defer p.mu.Unlock()
	if p.ch == nil {
		p.ch = make(chan struct{})
	}
	return p.ch
}

func (p *poller[T]) loop(ctx context.Context) {
	t := time.NewTicker(p.interval)
	defer t.Stop()
	for {
		select {
		case <-ctx.Done():
			return
		case <-t.C:
		}
		v := p.read()
		p.mu.Lock()
		if v != p.last {
			p.last = v
			if p.ch != nil {
				close(p.ch)
				p.ch = nil
			}
		}
		p.mu.Unlock()
	}
}
