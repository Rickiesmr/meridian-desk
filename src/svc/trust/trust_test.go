// trust.json 的单元测试（R-006 第 3 条，K-06）：总是允许名单和配对的 iPhone 共用一个文件时互不覆盖、重启后还在；
// 写盘失败时内存里也不改；文件坏了拒绝加载（不当成空名单，免得悄悄丢掉授权）。
package trust

import (
	"encoding/json"
	"os"
	"path/filepath"
	"testing"
	"time"
)

// 总是允许存盘后重启还在（R-014 更新不丢“总是允许”），别的模块的键（已配对 iPhone）原样保留。
func TestAlwaysKeepsOtherKeysAndSurvivesReload(t *testing.T) {
	path := filepath.Join(t.TempDir(), "trust.json")
	if err := Put(path, "paired_phones", []map[string]string{{"id": "p1"}}); err != nil {
		t.Fatal(err)
	}
	a, err := LoadAlways(path)
	if err != nil {
		t.Fatal(err)
	}
	now := time.Date(2026, 12, 10, 8, 0, 0, 0, time.UTC)
	if err := a.Set("u-bob", "bob", true, now); err != nil {
		t.Fatal(err)
	}
	b, err := LoadAlways(path)
	if err != nil || !b.Has("u-bob") || b.List()[0].DisplayName != "bob" || b.List()[0].Since != "2026-12-10T08:00:00Z" {
		t.Fatalf("重读要还在：%+v %v", b, err)
	}
	raw, _ := Read(path)
	if _, ok := raw["paired_phones"]; !ok {
		t.Fatal("已配对 iPhone 不能被盖掉")
	}
	var v int
	_ = json.Unmarshal(raw["schema_version"], &v)
	if v != Version {
		t.Fatalf("schema_version %d", v)
	}
	if err := b.Set("u-bob", "", false, now); err != nil || b.Has("u-bob") {
		t.Fatal("要能删掉")
	}
	if c, _ := LoadAlways(path); c.Has("u-bob") {
		t.Fatal("删掉也要存盘")
	}
}

// 写不进去时名单不变（界面不会显示一个重启就没了的“总是允许”）。
func TestAlwaysUnchangedWhenSaveFails(t *testing.T) {
	dir := t.TempDir()
	path := filepath.Join(dir, "trust.json")
	if err := os.Mkdir(path, 0o700); err != nil { // 同名目录：读写都失败
		t.Fatal(err)
	}
	a := &Always{path: path}
	if err := a.Set("u-bob", "bob", true, time.Now()); err == nil || a.Has("u-bob") {
		t.Fatalf("存盘失败要报错且不改内存：%v", err)
	}
}

func TestLoadRejectsBrokenFile(t *testing.T) {
	path := filepath.Join(t.TempDir(), "trust.json")
	_ = os.WriteFile(path, []byte(`{"always_allow": 3}`), 0o600)
	if _, err := LoadAlways(path); err == nil {
		t.Fatal("坏文件要报错，不能当成空名单（否则总是允许悄悄丢了）")
	}
}
