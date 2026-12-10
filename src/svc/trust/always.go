// 总是允许名单（trust.json 的 always_allow，R-006 第 3、5 条）。增删由准入状态机决定（admission.SetAlwaysAllow 动作），
// 这里只负责存盘和给分享管理页读。
package trust

import (
	"encoding/json"
	"fmt"
	"sync"
	"time"
)

// Person 是名单里的一个人。只按 PersonID（Tailscale 用户编号，单向门 U-3）认人，显示名只用于界面。
type Person struct {
	PersonID    string `json:"person_id"`
	DisplayName string `json:"display_name"`
	Since       string `json:"since"` // 加入时间，RFC 3339
}

// Always 是总是允许名单。并发安全。path 为空时只在内存（单测）。
type Always struct {
	path string
	mu   sync.Mutex
	list []Person
}

// LoadAlways 读 trust.json 的 always_allow；文件或键不存在时是空的。
func LoadAlways(path string) (*Always, error) {
	a := &Always{path: path}
	raw, err := Read(path)
	if err != nil {
		return nil, err
	}
	if b, ok := raw["always_allow"]; ok {
		if err := json.Unmarshal(b, &a.list); err != nil {
			return nil, fmt.Errorf("trust.json 的 always_allow 损坏: %w", err)
		}
	}
	return a, nil
}

// List 返回名单副本，按加入先后。
func (a *Always) List() []Person {
	a.mu.Lock()
	defer a.mu.Unlock()
	return append([]Person(nil), a.list...)
}

// Has 判断这个人在不在名单里。
func (a *Always) Has(personID string) bool {
	a.mu.Lock()
	defer a.mu.Unlock()
	for _, p := range a.list {
		if p.PersonID == personID {
			return true
		}
	}
	return false
}

// Set 把一个人加进或移出名单并存盘。已经是那样时不写盘。先写盘再改内存：写不进去时名单不变，
// 界面不会显示一个重启就没了的“总是允许”。
func (a *Always) Set(personID, name string, on bool, now time.Time) error {
	a.mu.Lock()
	defer a.mu.Unlock()
	next := []Person{}
	had := false
	for _, p := range a.list {
		if p.PersonID == personID {
			had = true
			continue
		}
		next = append(next, p)
	}
	if had == on {
		return nil
	}
	if on {
		next = append(next, Person{PersonID: personID, DisplayName: name, Since: now.UTC().Format(time.RFC3339)})
	}
	if err := Put(a.path, "always_allow", next); err != nil {
		return err
	}
	a.list = next
	return nil
}
