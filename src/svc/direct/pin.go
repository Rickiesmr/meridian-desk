// 公网直连的 PIN（R-036）：6 位随机数字，只在内存里；10 分钟内错 5 次就锁 10 分钟并换新 PIN，
// 防止拿到连接码的人在公网上猜（6 位数字一百万种，5 次猜中的概率是二十万分之一）。
package direct

import (
	"crypto/rand"
	"crypto/subtle"
	"fmt"
	"math/big"
	"sync"
	"time"
)

// 防猜 PIN（R-036）：6 位数 100 万种，10 分钟内错 5 次就锁 10 分钟并换一个 PIN，
// 一天最多猜几百次，猜中的机会可以忽略；锁住期间连对的也不放（不然锁了等于没锁）。
const (
	MaxWrong = 5
	Window   = 10 * time.Minute
	LockFor  = 10 * time.Minute
)

// Guard 管当前 PIN 和错误计数。只在内存里：服务重启就换一个 PIN，不往磁盘写（PIN 不该比连接码活得久）。
type Guard struct {
	mu     sync.Mutex
	pin    string
	wrong  []time.Time // 最近错的时刻，旧的在前
	locked time.Time   // 锁到什么时候；零值是没锁
}

// NewGuard 生成一个新 PIN。
func NewGuard() *Guard { return &Guard{pin: newPIN()} }

// PIN 是当前的 PIN（只给本机主界面显示）。
func (g *Guard) PIN() string {
	g.mu.Lock()
	defer g.mu.Unlock()
	return g.pin
}

// Renew 换一个 PIN、清掉错误计数和锁（分享管理页“换一个”）。
func (g *Guard) Renew() string {
	g.mu.Lock()
	defer g.mu.Unlock()
	g.pin, g.wrong, g.locked = newPIN(), nil, time.Time{}
	return g.pin
}

// Check 核对一次 PIN。回空是对了；"PIN_LOCKED" 是锁着；"DIRECT_PIN_WRONG" 是错了（第 5 次错时同时锁上、换 PIN，回 PIN_LOCKED）。
func (g *Guard) Check(pin string, now time.Time) string {
	g.mu.Lock()
	defer g.mu.Unlock()
	if now.Before(g.locked) {
		return "PIN_LOCKED"
	}
	if len(pin) == len(g.pin) && subtle.ConstantTimeCompare([]byte(pin), []byte(g.pin)) == 1 {
		return ""
	}
	keep := g.wrong[:0]
	for _, t := range g.wrong {
		if now.Sub(t) < Window {
			keep = append(keep, t)
		}
	}
	g.wrong = append(keep, now)
	if len(g.wrong) >= MaxWrong {
		g.pin, g.wrong, g.locked = newPIN(), nil, now.Add(LockFor)
		return "PIN_LOCKED"
	}
	return "DIRECT_PIN_WRONG"
}

func newPIN() string {
	n, err := rand.Int(rand.Reader, big.NewInt(1_000_000))
	if err != nil {
		panic(err) // 系统随机数坏了，不能发 PIN
	}
	return fmt.Sprintf("%06d", n.Int64())
}
