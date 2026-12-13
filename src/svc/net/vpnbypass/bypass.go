// Package vpnbypass 让组网流量绕过本机的全隧道 VPN（specs/005 R-501～R-505）。
//
// 系统自带 VPN 全隧道时，Windows 把物理网卡的“忽略默认路由”打开：IPv4 全走 VPN、IPv6 没有出口，
// 直连打不通，找中继也按 VPN 出口的位置找（用户家里实测被带到美国达拉斯）。只指定发包网卡绕不过去（实测），
// 经物理网卡网关的“单地址”路由不受影响，所以这里给组网要用的地址逐个加 /32、/128 路由。
//
// 这个文件只做跟平台无关的计算：要哪些路由、和上次比加什么删什么；读写系统路由表在 Table 的实现里（Windows）。
package vpnbypass

import (
	"errors"
	"net/netip"
	"sort"
)

// Gateway 是一块“忽略默认路由”的物理网卡上留着的默认网关：经它出去就绕开了全隧道 VPN。
type Gateway struct {
	If      uint64     // 网卡的 LUID
	NextHop netip.Addr // 网关地址（IPv6 一般是 fe80::…）
}

// Route 是一条我们要的单地址路由。
type Route struct {
	Dst     netip.Prefix // /32 或 /128
	If      uint64
	NextHop netip.Addr
}

// ErrExists 表示系统里已经有同样的路由（用户或别的程序加的）：不算我们的，之后也不删（R-504）。
var ErrExists = errors.New("路由已存在")

// Table 是系统路由表。Windows 实现见 table_windows.go。
type Table interface {
	// Gateways 返回两个地址族各自的绕行网关；该地址族没开全隧道 VPN 时为 nil（R-501）。
	Gateways() (v4, v6 *Gateway, err error)
	// Add 加一条路由；已经有了返回 ErrExists。
	Add(Route) error
	// Delete 删一条路由；本来就没有也算成功。
	Delete(Route) error
}

// maxTargets 是一次最多绕行的地址数：网络图里几十台电脑加上几十个中继节点也就一两百个，
// 设上限是防网络图异常时往路由表里灌几万条。
const maxTargets = 1024

// cgnat、tsULA 是组网自身的地址段，本来就走组网网卡，不能经物理网卡（R-502）。
var (
	cgnat = netip.MustParsePrefix("100.64.0.0/10")
	tsULA = netip.MustParsePrefix("fd7a:115c:a1e0::/48")
)

// Eligible 判断一个地址要不要绕行：只要公网单播（R-502）。
func Eligible(a netip.Addr) bool {
	a = a.Unmap()
	if !a.IsValid() || !a.IsGlobalUnicast() || a.IsPrivate() || a.IsLoopback() || a.IsLinkLocalUnicast() {
		return false
	}
	return !cgnat.Contains(a) && !tsULA.Contains(a)
}

// Want 算出要的路由：每个合格地址一条单地址路由，经同族网关；没有同族网关的地址跳过。结果去重、排好序。
func Want(targets []netip.Addr, v4, v6 *Gateway) []Route {
	seen := map[Route]bool{}
	var out []Route
	for _, a := range targets {
		if len(out) >= maxTargets {
			break
		}
		a = a.Unmap()
		if !Eligible(a) {
			continue
		}
		g := v6
		if a.Is4() {
			g = v4
		}
		if g == nil {
			continue
		}
		r := Route{Dst: netip.PrefixFrom(a, a.BitLen()), If: g.If, NextHop: g.NextHop}
		if !seen[r] {
			seen[r] = true
			out = append(out, r)
		}
	}
	sort.Slice(out, func(i, j int) bool { return out[i].Dst.Addr().Less(out[j].Dst.Addr()) })
	return out
}

// Result 是一次同步的结果，只有条数，日志不写地址（R-505）。
type Result struct {
	Added, Removed, Owned int
	HasV4, HasV6          bool
}

// Syncer 记着自己加过哪些路由，每次同步把它们改成“现在要的”。不是并发安全的，由一个协程调用。
type Syncer struct {
	T     Table
	Owned map[Route]bool
	// Save 在自己的路由集合变了之后调用，把它记到盘上，异常退出后下次启动能删掉（R-504）；可为 nil。
	Save func([]Route)
}

// Sync 读当前网关，按 targets 加缺的、删过时的。网关读失败时什么都不动（宁可保持原样，也不误删误加）。
func (s *Syncer) Sync(targets []netip.Addr) (Result, error) {
	v4, v6, err := s.T.Gateways()
	if err != nil {
		return Result{}, err
	}
	if s.Owned == nil {
		s.Owned = map[Route]bool{}
	}
	want := Want(targets, v4, v6)
	wantSet := make(map[Route]bool, len(want))
	for _, r := range want {
		wantSet[r] = true
	}
	res := Result{HasV4: v4 != nil, HasV6: v6 != nil}
	changed := false
	var errs []error
	// 先加新的再删旧的：网关或前缀变化时，新路由先就位，正在用的路径少断一会儿
	for _, r := range want {
		if s.Owned[r] {
			continue
		}
		switch err := s.T.Add(r); {
		case err == nil:
			s.Owned[r] = true
			res.Added++
			changed = true
		case errors.Is(err, ErrExists):
			// 别人加的同一条：流量照样走物理网卡，不记为自己的（R-504）
		default:
			errs = append(errs, err)
		}
	}
	for r := range s.Owned {
		if wantSet[r] {
			continue
		}
		if err := s.T.Delete(r); err != nil {
			errs = append(errs, err)
			continue
		}
		delete(s.Owned, r)
		res.Removed++
		changed = true
	}
	res.Owned = len(s.Owned)
	if changed && s.Save != nil {
		s.Save(s.list())
	}
	return res, errors.Join(errs...)
}

// Clear 删掉自己加过的全部路由（服务退出时，R-501）。
func (s *Syncer) Clear() (int, error) {
	var errs []error
	n := 0
	for r := range s.Owned {
		if err := s.T.Delete(r); err != nil {
			errs = append(errs, err)
			continue
		}
		delete(s.Owned, r)
		n++
	}
	if s.Save != nil {
		s.Save(s.list())
	}
	return n, errors.Join(errs...)
}

func (s *Syncer) list() []Route {
	out := make([]Route, 0, len(s.Owned))
	for r := range s.Owned {
		out = append(out, r)
	}
	sort.Slice(out, func(i, j int) bool { return out[i].Dst.Addr().Less(out[j].Dst.Addr()) })
	return out
}
