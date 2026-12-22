// 本机配置读写的单元测试（docs/standards/database.md，R-014）。
package config

import (
	"errors"
	"os"
	"path/filepath"
	"testing"
)

func TestMissingFileGivesDefaults(t *testing.T) {
	s, err := Load(filepath.Join(t.TempDir(), "settings.json"))
	if err != nil || s != Defaults() {
		t.Fatalf("得到 %+v, %v", s, err)
	}
	if s.AllowControl {
		t.Fatal("默认不应允许被控")
	}
}

func TestSaveLoadRoundTrip(t *testing.T) {
	p := filepath.Join(t.TempDir(), "sub", "settings.json")
	want := Settings{SchemaVersion: CurrentVersion, AllowControl: true, FallbackDesktop: true}
	if err := Save(p, want); err != nil {
		t.Fatal(err)
	}
	got, err := Load(p)
	if err != nil || got != want {
		t.Fatalf("得到 %+v, %v", got, err)
	}
	left, _ := filepath.Glob(filepath.Join(filepath.Dir(p), "*.tmp"))
	if len(left) != 0 {
		t.Fatalf("留下了临时文件 %v", left)
	}
}

func TestNewerVersionIsReadOnly(t *testing.T) {
	p := filepath.Join(t.TempDir(), "settings.json")
	os.WriteFile(p, []byte(`{"schema_version": 99, "allow_control": true, "future_field": 1}`), 0o600)
	s, err := Load(p)
	if !errors.Is(err, ErrNewerVersion) {
		t.Fatalf("应返回 ErrNewerVersion，得到 %v", err)
	}
	if !s.AllowControl {
		t.Fatal("新版本文件里认识的字段仍应读出")
	}
}

func TestCorruptFileIsError(t *testing.T) {
	p := filepath.Join(t.TempDir(), "settings.json")
	os.WriteFile(p, []byte(`{not json`), 0o600)
	if _, err := Load(p); err == nil {
		t.Fatal("损坏的文件应报错")
	}
}

// 文件里没写的字段取默认值：版本 1 发布前加的 no_sleep_on_power（R-016）、0.1.50 加的 pause_airdrop（R-045）都不走迁移，
// 旧文件读出来也要是默认开。
func TestMissingFieldTakesDefault(t *testing.T) {
	p := filepath.Join(t.TempDir(), "settings.json")
	os.WriteFile(p, []byte(`{"schema_version": 1, "allow_control": true}`), 0o600)
	s, err := Load(p)
	if err != nil || !s.AllowControl || !s.NoSleepOnPower || !s.PauseAirDrop {
		t.Fatalf("得到 %+v, %v", s, err)
	}
}
