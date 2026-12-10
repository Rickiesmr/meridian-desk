//go:build !windows

package guard

// OfficialClientRunning：Mac 上的检测（官方 App 的网络扩展）随 Mac 安装包一起做（K-12 剩下的，state.json deferred），
// 现在当作没有。
func OfficialClientRunning() bool { return false }
