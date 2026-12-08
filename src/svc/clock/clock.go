// Package clock 是组网服务的时钟。生产用系统时钟；验收测试的 fakenet 构建用假组网给的时间，
// 由驱动 Fleet.advance 推进（specs/001-一体化远控/design.md「验收驱动层架构」）。
package clock

import (
	"sort"
	"sync"
	"time"
)

// Clock 给出当前时间，并在某个时刻调用函数。准入状态机的计时器靠代数作废，所以不提供取消。
type Clock interface {
	Now() time.Time
	At(t time.Time, f func())
}

// Real 是系统时钟。
type Real struct{}

// Now 返回系统时间。
func (Real) Now() time.Time { return time.Now() }

// At 在 t 时调用 f（在新协程里）。
func (Real) At(t time.Time, f func()) { time.AfterFunc(time.Until(t), f) }

// Fake 是由外部推进的时钟：Set 把时间拨到某刻，到点的函数按时刻先后依次调用。
type Fake struct {
	mu     sync.Mutex
	now    time.Time
	timers []fakeTimer
	seq    int
}

type fakeTimer struct {
	at  time.Time
	seq int // 同一时刻按登记先后
	f   func()
}

// NewFake 返回停在 now 的假时钟。
func NewFake(now time.Time) *Fake { return &Fake{now: now} }

// Now 返回假时钟的当前时间。
func (c *Fake) Now() time.Time {
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.now
}

// At 登记一个到 t 调用的函数；t 已经过了就在下一次 Set 时调用。
func (c *Fake) At(t time.Time, f func()) {
	c.mu.Lock()
	c.seq++
	c.timers = append(c.timers, fakeTimer{at: t, seq: c.seq, f: f})
	c.mu.Unlock()
}

// Set 把时间拨到 now（不会往回拨），并在调用方协程里依次调用到点的函数。
func (c *Fake) Set(now time.Time) {
	c.mu.Lock()
	if now.After(c.now) {
		c.now = now
	}
	var due, rest []fakeTimer
	for _, t := range c.timers {
		if !t.at.After(c.now) {
			due = append(due, t)
		} else {
			rest = append(rest, t)
		}
	}
	c.timers = rest
	c.mu.Unlock()
	sort.Slice(due, func(i, j int) bool {
		if !due[i].at.Equal(due[j].at) {
			return due[i].at.Before(due[j].at)
		}
		return due[i].seq < due[j].seq
	})
	for _, t := range due {
		t.f()
	}
}
