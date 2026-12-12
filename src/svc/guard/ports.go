// 推流端口有没有被别的程序占着（需求 003 R-041）。2026-12-12 用户的 Mac 上另装着 Homebrew 的 Sunshine，占着 47989、48010，
// 我们的推流进程绑不上端口、两秒就退出，三次后守护停下，向导却只显示“缺少权限”，看不出真正原因。
package guard

import (
	"fmt"
	"net"
	"time"
)

// StreamPortTaken 返回第一个已经有程序在听的推流 TCP 端口。只在我们自己的推流进程没在跑时有意义：它在跑时这些端口本来就是它的。
// 用连接而不是试着监听：监听会在 Mac 上触发防火墙“是否允许传入连接”的询问；Go 的监听带 SO_REUSEADDR，
// 在 Mac 上绑 127.0.0.1 时别人占着 0.0.0.0 也能绑上，会漏判。
func StreamPortTaken() (int, bool) {
	for _, p := range StreamTCP {
		c, err := net.DialTimeout("tcp", fmt.Sprintf("127.0.0.1:%d", p), 300*time.Millisecond)
		if err == nil {
			c.Close()
			return p, true
		}
	}
	return 0, false
}
