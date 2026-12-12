// migrateDir 的测试（specs/004 T-R402-1）：升级时旧数据目录搬到新名字下，已有新目录时不覆盖。
package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestMigrateDirMovesLegacy(t *testing.T) {
	base := t.TempDir()
	old, cur := filepath.Join(base, "onedesk"), filepath.Join(base, "Meridian Desk")
	if err := os.MkdirAll(filepath.Join(old, "tailscale"), 0o700); err != nil {
		t.Fatal(err)
	}
	os.WriteFile(filepath.Join(old, "settings.json"), []byte(`{"v":1}`), 0o600)
	dir, note := migrateDir(old, cur)
	if dir != cur || note == "" {
		t.Fatalf("got %q %q", dir, note)
	}
	if b, err := os.ReadFile(filepath.Join(cur, "settings.json")); err != nil || string(b) != `{"v":1}` {
		t.Fatalf("settings not moved: %v", err)
	}
	if _, err := os.Stat(filepath.Join(cur, "tailscale")); err != nil {
		t.Fatal("组网状态目录没搬过去")
	}
	if _, err := os.Stat(old); !os.IsNotExist(err) {
		t.Fatal("旧目录还在")
	}
}

func TestMigrateDirKeepsExisting(t *testing.T) {
	base := t.TempDir()
	old, cur := filepath.Join(base, "onedesk"), filepath.Join(base, "Meridian Desk")
	os.MkdirAll(old, 0o700)
	os.MkdirAll(cur, 0o700)
	os.WriteFile(filepath.Join(cur, "settings.json"), []byte("new"), 0o600)
	if dir, note := migrateDir(old, cur); dir != cur || note != "" {
		t.Fatalf("got %q %q", dir, note)
	}
	if _, err := os.Stat(old); err != nil {
		t.Fatal("新目录已在时不该动旧目录")
	}
}

func TestMigrateDirFreshInstall(t *testing.T) {
	base := t.TempDir()
	cur := filepath.Join(base, "Meridian Desk")
	if dir, note := migrateDir(filepath.Join(base, "onedesk"), cur); dir != cur || note != "" {
		t.Fatalf("got %q %q", dir, note)
	}
}
