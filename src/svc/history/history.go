// Package history 是连接记录 history.jsonl：分享管理页“最近谁连过”读它（R-006；字段见
// docs/system/data-dictionary.md「history.jsonl」）。一行一条 JSON、只追加；只记建立了的会话，被拒、无人响应不记。
// 不记剪贴板、画面、按键，只记谁、何时、多久、怎么放行的。
package history

import (
	"bufio"
	"bytes"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"sync"
	"time"
)

// 保留规则（design.md「文件」、data-dictionary.md）：最多 500 条、最长 180 天，组网服务启动时和每天一次裁剪。
// 一家人一天连几次，500 条够看一两年里最近的；180 天是“家庭成员的使用记录不留太久”（敏感级别中）。
const (
	MaxEntries = 500
	MaxAge     = 180 * 24 * time.Hour
)

// lineVersion 是每行的 v（格式版本）。
const lineVersion = 1

// Entry 是一条连接记录。
type Entry struct {
	V          int    `json:"v"`
	At         string `json:"at"` // 会话开始时间，RFC 3339（UTC）
	PersonID   string `json:"person_id"`
	Who        string `json:"who"`         // 控制者显示名（记录时的名字）
	FromDevice string `json:"from_device"` // 控制端设备名
	Seconds    int    `json:"seconds"`     // 会话时长
	How        string `json:"how"`         // own / always / asked / phone（admission.How）
}

// Log 是一个 history.jsonl。并发安全。path 为空时只在内存（单测）。
type Log struct {
	path string
	mu   sync.Mutex
	mem  []Entry
}

// Open 返回 path 上的连接记录；文件不存在时是空的，第一次追加时建。
func Open(path string) *Log { return &Log{path: path} }

// Append 追加一条（会话结束时写，那时才知道时长）。
func (l *Log) Append(e Entry) error {
	e.V = lineVersion
	l.mu.Lock()
	defer l.mu.Unlock()
	if l.path == "" {
		l.mem = append(l.mem, e)
		return nil
	}
	b, err := json.Marshal(e)
	if err != nil {
		return err
	}
	if err := os.MkdirAll(filepath.Dir(l.path), 0o700); err != nil {
		return err
	}
	f, err := os.OpenFile(l.path, os.O_CREATE|os.O_APPEND|os.O_WRONLY, 0o600)
	if err != nil {
		return err
	}
	defer f.Close()
	_, err = f.Write(append(b, '\n'))
	return err
}

// Recent 返回最近 n 条，新的在前。读不懂的行跳过（升级前后格式不同、写一半断电），不让整页读不出来。
func (l *Log) Recent(n int) ([]Entry, error) {
	l.mu.Lock()
	all, err := l.readLocked()
	l.mu.Unlock()
	if err != nil {
		return nil, err
	}
	out := []Entry{}
	for i := len(all) - 1; i >= 0 && len(out) < n; i-- {
		out = append(out, all[i])
	}
	return out, nil
}

// Trim 按保留规则裁掉旧的：超过 MaxAge 的、超出最近 MaxEntries 条的。没有要裁的不写盘。
func (l *Log) Trim(now time.Time) error {
	l.mu.Lock()
	defer l.mu.Unlock()
	all, err := l.readLocked()
	if err != nil {
		return err
	}
	keep := []Entry{}
	for _, e := range all {
		if t, err := time.Parse(time.RFC3339, e.At); err == nil && now.Sub(t) <= MaxAge {
			keep = append(keep, e)
		}
	}
	if len(keep) > MaxEntries {
		keep = keep[len(keep)-MaxEntries:]
	}
	if len(keep) == len(all) {
		return nil
	}
	if l.path == "" {
		l.mem = keep
		return nil
	}
	var buf bytes.Buffer
	for _, e := range keep {
		b, _ := json.Marshal(e)
		buf.Write(append(b, '\n'))
	}
	tmp := l.path + ".tmp"
	if err := os.WriteFile(tmp, buf.Bytes(), 0o600); err != nil {
		return err
	}
	return os.Rename(tmp, l.path)
}

func (l *Log) readLocked() ([]Entry, error) {
	if l.path == "" {
		return append([]Entry(nil), l.mem...), nil
	}
	f, err := os.Open(l.path)
	if errors.Is(err, os.ErrNotExist) {
		return nil, nil
	}
	if err != nil {
		return nil, err
	}
	defer f.Close()
	var out []Entry
	sc := bufio.NewScanner(f)
	for sc.Scan() {
		var e Entry
		if json.Unmarshal(sc.Bytes(), &e) == nil && e.At != "" {
			out = append(out, e)
		}
	}
	return out, sc.Err()
}
