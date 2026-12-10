// Package trust 读写 trust.json（信任名单，字段见 docs/system/data-dictionary.md「trust.json」）。
//
// 文件里有两个模块的数据：总是允许名单（always_allow，准入状态机决定增删，R-006 第 3、5 条，本包的 Always）和
// 已配对 iPhone（paired_phones，pairing 包，R-019）。两个都在组网服务进程里写，所以读改写要用同一把锁，
// 否则一边存“总是允许”、一边存配对时后写的会把先写的盖掉。每次只改自己的键，别的键原样写回。
// 文件只有组网服务（SYSTEM / root）能写：它决定谁能免询问控制本机。
package trust

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"path/filepath"
	"sync"
)

// Version 是 trust.json 的 schema_version（data-dictionary.md 当前版本 1）。
const Version = 1

// locks 按文件路径各一把锁：同一个文件的读改写在进程里串行。
var locks sync.Map

func lockFor(path string) *sync.Mutex {
	m, _ := locks.LoadOrStore(path, &sync.Mutex{})
	return m.(*sync.Mutex)
}

// Read 读整个 trust.json 成键值；文件不存在时是空的。path 为空时（单测）也是空的。
func Read(path string) (map[string]json.RawMessage, error) {
	if path == "" {
		return map[string]json.RawMessage{}, nil
	}
	l := lockFor(path)
	l.Lock()
	defer l.Unlock()
	return readLocked(path)
}

// Put 把一个键改成 v 并存盘（先写临时文件再改名，写一半断电不会留下坏文件），别的键原样保留。path 为空时什么都不做。
func Put(path, key string, v any) error {
	if path == "" {
		return nil
	}
	l := lockFor(path)
	l.Lock()
	defer l.Unlock()
	raw, err := readLocked(path)
	if err != nil {
		return err
	}
	raw["schema_version"], _ = json.Marshal(Version)
	if raw[key], err = json.Marshal(v); err != nil {
		return err
	}
	b, _ := json.MarshalIndent(raw, "", "  ")
	if err := os.MkdirAll(filepath.Dir(path), 0o700); err != nil {
		return err
	}
	tmp := path + ".tmp"
	if err := os.WriteFile(tmp, append(b, '\n'), 0o600); err != nil {
		return err
	}
	return os.Rename(tmp, path)
}

func readLocked(path string) (map[string]json.RawMessage, error) {
	raw := map[string]json.RawMessage{}
	b, err := os.ReadFile(path)
	if errors.Is(err, os.ErrNotExist) {
		return raw, nil
	}
	if err != nil {
		return nil, err
	}
	if err := json.Unmarshal(b, &raw); err != nil {
		return nil, fmt.Errorf("trust.json 损坏 %s: %w", path, err)
	}
	return raw, nil
}
