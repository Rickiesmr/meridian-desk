// 服务启动时清理写到一半留下的临时文件（RemoveLeftovers，docs/standards/database.md；bugfix.md 2026-12-30）。
package config

import (
	"os"
	"path/filepath"
	"testing"
	"time"
)

func TestRemoveLeftoversOnlyTouchesOldTemps(t *testing.T) {
	dir, now := t.TempDir(), time.Now()
	put := func(name string, age time.Duration) {
		p := filepath.Join(dir, name)
		if err := os.WriteFile(p, nil, 0o600); err != nil {
			t.Fatal(err)
		}
		if err := os.Chtimes(p, now.Add(-age), now.Add(-age)); err != nil {
			t.Fatal(err)
		}
	}
	put(".peers.json-123.tmp", 2*time.Hour)
	put(".peers.json-456.tmp", time.Minute) // 可能正在写
	put("peers.json", 2*time.Hour)
	put("trust.json.tmp", 2*time.Hour) // 不是 WriteFileAtomic 写的
	if n := RemoveLeftovers(dir, now); n != 1 {
		t.Fatalf("只该删一个，删了 %d", n)
	}
	left, _ := os.ReadDir(dir)
	if len(left) != 3 {
		t.Fatalf("别的都要留着：%v", left)
	}
}
