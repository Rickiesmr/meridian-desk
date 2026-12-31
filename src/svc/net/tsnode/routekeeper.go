// 盯着组网路由，丢了就补回去（R-002、D-11；bugfix.md 2026-12-31「退出官方 Tailscale 后 Mac 谁都连不上」）。
//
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

// routeKeeper 包住平台的路由实现，记住该有哪些路由。
type routeKeeper struct {
	router.Router
	logf  logger.Logf
	table func() (map[netip.Prefix]bool, error) // 系统路由表里现有的网段，不管归哪块网卡
	add   func(netip.Prefix) error              // 把这个网段指到我们的网卡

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

// check 对一次路由表，缺的补上。网段被别的网卡占着时不动：两个组网抢路由谁都用不了，
// D-11 定的是提示用户退出官方客户端，不和它抢。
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
	added := 0
	err = nil
	for _, p := range k.want {
		if have[p] {
			continue
		}
		if e := k.add(p); e != nil {
			err = e
			continue
		}
		added++
	}
	if added > 0 {
		// route 命令没报错不等于加上了，再读一次表才算数；不然每 5 秒记一次“已补回”，实际却没有
		have, e := k.table()
		for _, p := range k.want {
			if e == nil && err == nil && !have[p] {
				err = errors.New("加了但路由表里没有")
			}
		}
		if err == nil {
			k.logf("meridiandesk: 组网路由丢了 %d 条，已补回", added)
		}
	}
	k.report(err)
}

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
