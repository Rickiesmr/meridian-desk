//go:build !windows && !darwin

package guard

// OfficialClientRunning：Win、Mac 以外（开发用的 Linux 构建）当作没有。
func OfficialClientRunning() bool { return false }
