// Package peercache 是对端缓存 peers.json（docs/system/data-dictionary.md「peers.json」；R-004、R-011、R-017，K-02）：
// 握手成功过的节点的安装编号、名字、系统、版本、FileVault 和上次在线时间。组网服务重启后、或那台电脑离线时，
// 设备列表按它显示“离线”行；只补充组网状态里还在的节点，由调用方（node）按组网状态取用，这里不判断。
package peercache

import (
	"encoding/json"
	"errors"
	"fmt"
	"os"
	"sync"
	"time"

	"meridiandesk/svc/config"
)

// CurrentVersion 是本版本写出的 schema_version。
const CurrentVersion = 1

// Entry 是一个握手成功过的节点。字段含义见数据字典。
type Entry struct {
	NodeID     string    `json:"node_id"`
	InstallID  string    `json:"install_id"`
	Name       string    `json:"name"`
	OS         string    `json:"os"`
	OSDisplay  string    `json:"os_display"`
	FormFactor string    `json:"form_factor,omitempty"` // 电脑形态（guard.FormDesktop 等），离线时检查器照样画对渲染图
	AppVersion string    `json:"app_version"`
	FileVault  bool      `json:"filevault"`
	LastSeen   time.Time `json:"last_seen"`
}

type file struct {
	SchemaVersion int     `json:"schema_version"`
	Peers         []Entry `json:"peers"`
}

// Cache 是内存里的对端缓存，改了就写回文件。并发安全。
type Cache struct {
	path     string // 为空时只在内存（单元测试）
	readOnly bool   // 文件由更新的版本写出：只读，免得降级后把新字段写丢
	mu       sync.Mutex
	entries  map[string]Entry
}

// Load 读 path；文件不存在时返回空缓存。文件损坏时返回空缓存和错误：缓存丢了只是离线的电脑暂时不显示，
// 不该让组网服务起不来，调用方记日志后照常用。path 为空时只在内存。
func Load(path string) (*Cache, error) {
	c := &Cache{path: path, entries: map[string]Entry{}}
	if path == "" {
		return c, nil
	}
	b, err := os.ReadFile(path)
	if errors.Is(err, os.ErrNotExist) {
		return c, nil
	}
	if err != nil {
		return c, err
	}
	var f file
	if err := json.Unmarshal(b, &f); err != nil {
		return c, fmt.Errorf("对端缓存损坏 %s: %w", path, err)
	}
	c.readOnly = f.SchemaVersion > CurrentVersion
	for _, e := range f.Peers {
		c.entries[e.NodeID] = e
	}
	return c, nil
}

// Get 返回节点 nodeID 的缓存。
func (c *Cache) Get(nodeID string) (Entry, bool) {
	c.mu.Lock()
	defer c.mu.Unlock()
	e, ok := c.entries[nodeID]
	return e, ok
}

// Put 记下一个节点；和原来一样时不写文件。
func (c *Cache) Put(e Entry) error {
	c.mu.Lock()
	defer c.mu.Unlock()
	if old, ok := c.entries[e.NodeID]; ok && old == e {
		return nil
	}
	c.entries[e.NodeID] = e
	return c.saveLocked()
}

// Seen 把节点的上次在线时间改成 at（那台电脑刚离线、或本机组网服务要退出时调用）；没有缓存的节点不管。
func (c *Cache) Seen(nodeID string, at time.Time) error {
	c.mu.Lock()
	defer c.mu.Unlock()
	e, ok := c.entries[nodeID]
	if !ok || !at.After(e.LastSeen) {
		return nil
	}
	e.LastSeen = at
	c.entries[nodeID] = e
	return c.saveLocked()
}

func (c *Cache) saveLocked() error {
	if c.path == "" || c.readOnly {
		return nil
	}
	f := file{SchemaVersion: CurrentVersion}
	for _, e := range c.entries {
		f.Peers = append(f.Peers, e)
	}
	b, err := json.MarshalIndent(f, "", "  ")
	if err != nil {
		return err
	}
	return config.WriteFileAtomic(c.path, b)
}
