// 连接记录的单元测试（R-006 第 5 条，K-06）：追加后新的在前、坏行跳过、按条数和天数裁剪。
// 时长写字面数字（500 条、180 天），不引用包里的常量：有人改了上限，测试要红，提醒他先改需求。
package history

import (
	"os"
	"path/filepath"
	"testing"
	"time"
)

func at(t time.Time) string { return t.UTC().Format(time.RFC3339) }

func TestRecentNewestFirstAndSkipsBrokenLines(t *testing.T) {
	path := filepath.Join(t.TempDir(), "history.jsonl")
	l := Open(path)
	t0 := time.Date(2026, 12, 10, 9, 0, 0, 0, time.UTC)
	_ = l.Append(Entry{At: at(t0), Who: "bob", How: "asked", Seconds: 60})
	f, _ := os.OpenFile(path, os.O_APPEND|os.O_WRONLY, 0o600)
	_, _ = f.WriteString("{写一半断电\n")
	f.Close()
	_ = l.Append(Entry{At: at(t0.Add(time.Hour)), Who: "carol", How: "always"})
	got, err := l.Recent(10)
	if err != nil || len(got) != 2 || got[0].Who != "carol" || got[1].Who != "bob" || got[1].V != 1 {
		t.Fatalf("新的在前、跳过坏行：%+v %v", got, err)
	}
	if one, _ := l.Recent(1); len(one) != 1 || one[0].Who != "carol" {
		t.Fatalf("只要最近 1 条：%+v", one)
	}
}

// 保留规则：180 天、500 条（data-dictionary.md「history.jsonl」）。
func TestTrimKeepsLast500Within180Days(t *testing.T) {
	path := filepath.Join(t.TempDir(), "history.jsonl")
	l := Open(path)
	now := time.Date(2026, 12, 10, 0, 0, 0, 0, time.UTC)
	_ = l.Append(Entry{At: at(now.Add(-MaxAge - time.Hour)), Who: "old"})
	_ = l.Append(Entry{At: at(now.Add(-MaxAge + time.Hour)), Who: "edge"})
	if err := l.Trim(now); err != nil {
		t.Fatal(err)
	}
	if got, _ := l.Recent(10); len(got) != 1 || got[0].Who != "edge" {
		t.Fatalf("超过 180 天的要裁掉：%+v", got)
	}
	for i := 0; i < MaxEntries+5; i++ {
		_ = l.Append(Entry{At: at(now.Add(time.Duration(i) * time.Second)), Who: "x"})
	}
	_ = l.Trim(now)
	got, _ := l.Recent(1000)
	if len(got) != MaxEntries || got[len(got)-1].At != at(now.Add(5*time.Second)) {
		t.Fatalf("只留最近 500 条：%d 条，最旧 %s", len(got), got[len(got)-1].At)
	}
}
