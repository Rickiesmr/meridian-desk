//go:build !windows

package guard

// OfficialClientRunning：只有 Windows 要提示退出官方客户端。Mac 上两个能同时开着（net/tsnode/routekeeper.go，
// D-11 2026-12-31 放开；之前这里查官方的网络扩展在不在跑）；开发用的 Linux 构建当作没有。
func OfficialClientRunning() bool { return false }
