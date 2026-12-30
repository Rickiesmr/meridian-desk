// Package config 读写组网服务的本机配置和状态文件（docs/standards/database.md，R-014 更新后设置不丢）。
// 文件是带 schema_version 的 JSON；读到旧版本按顺序迁移，读到比自己新的版本只读不写，方便降级回滚。
package config

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"time"
)

// CurrentVersion 是本版本写出的 schema_version。加字段时加 1，并在 migrations 里补一个迁移函数。
const CurrentVersion = 1

// Settings 是组网服务的本机设置。字段含义登记在 docs/system/data-dictionary.md。
type Settings struct {
	SchemaVersion int `json:"schema_version"`
	// AllowControl 对应界面上的「允许被控」开关（R-003）。
	AllowControl bool `json:"allow_control"`
	// FallbackDesktop 对应「兜底远程桌面」开关（R-010）。
	FallbackDesktop bool `json:"fallback_desktop"`
	// NoSleepOnPower 对应「接着电源时不睡眠」开关（R-016），默认开。
	NoSleepOnPower bool `json:"no_sleep_on_power"`
	// InstallID 是安装编号（UUID v4），首次启动生成；同一台电脑的多个组网节点据此合成一行（R-004）。
	InstallID string `json:"install_id"`
	// DirectOn 对应分享管理页「公网直连」开关（R-036），默认关。旧设置文件没有这个字段，读出来就是关。
	DirectOn bool `json:"direct_on"`
	// PauseAirDrop 对应「远程时暂停隔空投送」开关（R-045，只有 Mac 用），默认开。旧设置文件没有这个字段，读出来是默认值。
	PauseAirDrop bool `json:"pause_airdrop"`
}

// Defaults 是首次安装时的设置：默认不允许被控，由首次向导打开，避免装上就被人连；
// 防睡眠默认开（R-016：开了允许被控就该随时连得上，关掉要用户自己决定）；远程时暂停隔空投送默认开（R-045：不开画面每秒顿两下）。
func Defaults() Settings {
	return Settings{SchemaVersion: CurrentVersion, NoSleepOnPower: true, PauseAirDrop: true}
}

// ErrNewerVersion 表示文件由更新的版本写出。调用方应只读使用并提示升级，不要保存。
var ErrNewerVersion = errors.New("配置文件版本比本程序新")

// migrations[i] 把 schema_version i 的原始 JSON 升到 i+1。迁移只加字段、不删字段。
var migrations = map[int]func(map[string]any){}

// Load 读取设置；文件不存在时返回默认值。返回 ErrNewerVersion 时 Settings 仍可用（只读）。
func Load(path string) (Settings, error) {
	b, err := os.ReadFile(path)
	if errors.Is(err, os.ErrNotExist) {
		return Defaults(), nil
	}
	if err != nil {
		return Settings{}, err
	}
	var raw map[string]any
	if err := json.Unmarshal(b, &raw); err != nil {
		return Settings{}, fmt.Errorf("配置文件损坏 %s: %w", path, err)
	}
	v, _ := raw["schema_version"].(float64)
	ver := int(v)
	var newer error
	if ver > CurrentVersion {
		newer = ErrNewerVersion
	}
	for ; ver < CurrentVersion; ver++ {
		if m := migrations[ver]; m != nil {
			m(raw)
		}
	}
	raw["schema_version"] = max(ver, CurrentVersion)
	b, _ = json.Marshal(raw)
	s := Defaults() // 文件里没有的字段取默认值（版本 1 发布前加的字段不走迁移，data-dictionary.md）
	if err := json.Unmarshal(b, &s); err != nil {
		return Settings{}, err
	}
	return s, newer
}

// Save 写入设置（WriteFileAtomic）。
func Save(path string, s Settings) error {
	s.SchemaVersion = CurrentVersion
	b, err := json.MarshalIndent(s, "", "  ")
	if err != nil {
		return err
	}
	return WriteFileAtomic(path, b)
}

// RemoveLeftovers 删掉 WriteFileAtomic 写到一半被结束进程（升级、断电）留下的临时文件，返回删了几个。只在服务启动时调。
// 一小时以内的不碰：可能是别的进程正在写。删不掉就算了，它们不影响使用，只是越攒越多。
func RemoveLeftovers(dir string, now time.Time) int {
	files, _ := filepath.Glob(filepath.Join(dir, ".*.json*-*.tmp"))
	n := 0
	for _, f := range files {
		if st, err := os.Stat(f); err == nil && now.Sub(st.ModTime()) > time.Hour && os.Remove(f) == nil {
			n++
		}
	}
	return n
}

// WriteFileAtomic 先写同目录临时文件再改名：断电不会留下写了一半的文件。本机数据文件都用它写（docs/standards/database.md）。
func WriteFileAtomic(path string, b []byte) error {
	if err := os.MkdirAll(filepath.Dir(path), 0o750); err != nil {
		return err
	}
	tmp, err := os.CreateTemp(filepath.Dir(path), "."+filepath.Base(path)+"-*.tmp")
	if err != nil {
		return err
	}
	defer os.Remove(tmp.Name())
	if _, err := tmp.Write(b); err != nil {
		tmp.Close()
		return err
	}
	if err := tmp.Sync(); err != nil {
		tmp.Close()
		return err
	}
	if err := tmp.Close(); err != nil {
		return err
	}
	return os.Rename(tmp.Name(), path)
}
