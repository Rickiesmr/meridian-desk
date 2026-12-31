// 让 Mac 和官方 Tailscale 同时开着也连得进来，并盯着组网路由，丢了就补（R-002、D-11；bugfix.md 2026-12-31）。
//
// 同时开着：官方的给每台电脑加一条 /32，比我们的都具体，回包就想从它的网卡走。Mac 回包时先看本机地址属于哪块网卡，
// 再只在“限本网卡”（route -ifscope）的路由里找；找不到就报 No route to host。所以另加一条只限我们网卡的 100.64.0.0/10：
// 限本网卡的和普通的分开存，不和官方的冲突，也不影响别的程序。2026-12-31 在用户的 Mac 上开着官方的实测，
// 加之前 47910 和推流端口都连不上，加之后全通。放弃的办法：逐个套接字绑网卡，要改推流服务的上游代码，而且没有这条路由照样不通。
//
// 盯着：
// Mac 的路由表里同一个网段只能有一条路由。官方 Tailscale 开着时，去每台电脑的路由都归它，我们加自己的会失败；
// 而 Tailscale 引擎只在网络图变化时设一次路由，失败的也当作设好了。官方的一退出，它的路由跟着消失，我们的没人补，
// 这台 Mac 就谁都连不上、也没人连得上它，直到重启服务。
// 不改上游的路由代码，在外面包一层：上游合并时少一个补丁要维护，判断部分在哪个系统上都能测。
package tsnode

import (
	"context"
	"errors"
	"net/netip"
	"sync"
	"time"

	"go4.org/netipx"
	"tailscale.com/types/logger"
	"tailscale.com/wgengine/router"
)

// routeEvery 是多久对一次路由表。读一次表不到一毫秒；退出官方客户端后几秒内补好，赶在设备页 30 秒一次的重试之前。
const routeEvery = 5 * time.Second

// cgnat 是组网地址的整个范围（100.64.0.0/10）。限本网卡的路由直接盖整段：只有源地址是我们的包才查得到它，
// 不必跟着网络图增减。只管 IPv4：设备间协议和推流都用组网的 IPv4 地址。
var cgnat = netip.MustParsePrefix("100.64.0.0/10")

// routes 是系统路由表现状。
type routes struct {
	all    map[netip.Prefix]bool // 普通路由的网段，不管归哪块网卡
	scoped bool                  // 只限我们网卡的那条 cgnat 在不在
}

// routeKeeper 包住平台的路由实现，记住该有哪些路由。
type routeKeeper struct {
	router.Router
	logf  logger.Logf
	table func() (routes, error)                  // 系统路由表现状
	add   func(p netip.Prefix, scoped bool) error // 把这个网段指到我们的网卡；scoped 是只限我们的网卡

	mu   sync.Mutex // 引擎设路由和这里补路由不能交错，不然会把刚删掉的又加回去
	want []netip.Prefix
	last string // 上次补路由的错误，同一句不反复写日志
}

// Set 先照原样设，再记下该有的路由。设失败也记：官方客户端占着时必然失败，等它退出后由 check 补。
func (k *routeKeeper) Set(cfg *router.Config) error {
	k.mu.Lock()
	defer k.mu.Unlock()
	k.want = nil
	if cfg != nil {
		k.want = consolidate(cfg.Routes)
	}
	return k.Router.Set(cfg)
}

// check 对一次路由表，缺的补上。普通路由的网段被别的网卡占着时不动：
// 抢过来官方客户端就用不了，它占着我们也照样通（往外走它的，回包走限本网卡的那条）。
func (k *routeKeeper) check() {
	k.mu.Lock()
	defer k.mu.Unlock()
	if len(k.want) == 0 {
		return
	}
	have, err := k.table()
	if err != nil {
		k.report(err)
		return
	}
	n, scoped := k.missing(have)
	if n == 0 && !scoped {
		k.report(nil)
		return
	}
	if scoped {
		err = k.add(cgnat, true)
	}
	for _, p := range k.want {
		if !have.all[p] {
			if e := k.add(p, false); e != nil {
				err = e
			}
		}
	}
	if err == nil {
		// route 命令没报错不等于加上了，再读一次表才算数；不然每 5 秒记一次“已补”，实际却没有
		if have, err = k.table(); err == nil {
			if left, s := k.missing(have); left > 0 || s {
				err = errors.New("加了但路由表里没有")
			}
		}
	}
	if err == nil {
		k.logf("meridiandesk: 组网路由缺 %d 条、限本网卡的缺=%v，已补上", n, scoped)
	}
	k.report(err)
}

// missing 数普通路由缺几条、限本网卡的那条缺不缺。
func (k *routeKeeper) missing(have routes) (n int, scoped bool) {
	for _, p := range k.want {
		if !have.all[p] {
			n++
		}
	}
	return n, !have.scoped
}

// report 记补路由的错误，同一句只记一次。
func (k *routeKeeper) report(err error) {
	s := ""
	if err != nil {
		s = err.Error()
	}
	if s != "" && s != k.last {
		k.logf("meridiandesk: 补组网路由失败：%s", s)
	}
	k.last = s
}

// run 定时对路由表，直到 ctx 结束。
func (k *routeKeeper) run(ctx context.Context) {
	t := time.NewTicker(routeEvery)
	defer t.Stop()
	for {
		select {
		case <-ctx.Done():
			return
		case <-t.C:
			k.check()
		}
	}
}

// consolidate 照上游 router.ConsolidatingRoutes 合并相邻网段：系统里实际加的是合并后的，不合并就会把每条都当成丢了。
func consolidate(in []netip.Prefix) []netip.Prefix {
	var b netipx.IPSetBuilder
	for _, p := range in {
		b.AddPrefix(p)
	}
	set, err := b.IPSet()
	if err != nil {
		return in
	}
	return set.Prefixes()
}
