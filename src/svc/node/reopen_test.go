// 更新装完重新打开主界面的“版本变了”判断（R-028，node/reopen.go）。
package node

import "testing"

// TestVersionChanged：第一次运行不算升级；同一版本重启不算；换了版本算一次，之后同一版本再启动不再算（R-028）。
func TestVersionChanged(t *testing.T) {
	dir := t.TempDir()
	for i, c := range []struct {
		v    string
		want bool
	}{{"0.1.6", false}, {"0.1.6", false}, {"0.1.7", true}, {"0.1.7", false}, {"0.1.6", true}} {
		if got := VersionChanged(dir, c.v); got != c.want {
			t.Fatalf("第 %d 次启动 %s：得到 %v，应为 %v", i+1, c.v, got, c.want)
		}
	}
}
