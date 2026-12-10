// D-11 检测在本机真跑一次：查一个不存在的服务名要当作没有，不能报错卡住。
package guard

import "testing"

func TestOfficialClientRunningDoesNotPanic(t *testing.T) {
	t.Logf("本机官方 Tailscale 后台服务在跑：%v", OfficialClientRunning())
}
