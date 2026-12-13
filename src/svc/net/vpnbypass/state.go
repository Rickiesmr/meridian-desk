// 自己加过的路由记在组网状态目录的 vpn-bypass-routes.json（specs/005 R-504）：异常退出后下次启动按它删，
// 不靠“跃点是 3 的路由都是我们的”这种猜测去删，免得误删用户或别的程序的路由。
package vpnbypass

import (
	"encoding/json"
	"net/netip"
	"os"
	"path/filepath"
)

// StateFile 是记录文件名，放在组网状态目录里。
const StateFile = "vpn-bypass-routes.json"

type savedRoute struct {
	Dst     string `json:"dst"`
	If      uint64 `json:"if"`
	NextHop string `json:"next_hop"`
}

// LoadOwned 读记录；文件不在或读坏了返回空集合（读坏了最多留几条路由到重启，不影响使用）。
func LoadOwned(path string) map[Route]bool {
	out := map[Route]bool{}
	b, err := os.ReadFile(path)
	if err != nil {
		return out
	}
	var rs []savedRoute
	if json.Unmarshal(b, &rs) != nil {
		return out
	}
	for _, s := range rs {
		dst, err1 := netip.ParsePrefix(s.Dst)
		nh, err2 := netip.ParseAddr(s.NextHop)
		if err1 == nil && err2 == nil {
			out[Route{Dst: dst, If: s.If, NextHop: nh}] = true
		}
	}
	return out
}

// SaveTo 返回写记录的函数，给 Syncer.Save 用：先写临时文件再改名，断电不会留下半个文件。
func SaveTo(path string) func([]Route) {
	return func(rs []Route) {
		out := make([]savedRoute, 0, len(rs))
		for _, r := range rs {
			out = append(out, savedRoute{Dst: r.Dst.String(), If: r.If, NextHop: r.NextHop.String()})
		}
		b, err := json.Marshal(out)
		if err != nil {
			return
		}
		tmp, err := os.CreateTemp(filepath.Dir(path), ".vpn-bypass-*.tmp")
		if err != nil {
			return
		}
		_, werr := tmp.Write(b)
		cerr := tmp.Close()
		if werr != nil || cerr != nil || os.Rename(tmp.Name(), path) != nil {
			os.Remove(tmp.Name())
		}
	}
}
