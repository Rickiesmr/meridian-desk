// 已配对的 iPhone（trust.json 的 paired_phones，R-019；字段登记在 docs/system/data-dictionary.md「trust.json」）。
//
// trust.json 里还有总是允许名单（always_allow，trust 包）：读改写都经 trust 包，同一把锁，只改 paired_phones，
// 其余键原样写回，两个模块各管各的字段，不会互相覆盖。文件只有组网服务（SYSTEM / root）能写。
package pairing

import (
	"encoding/json"
	"fmt"
	"sync"

	"meridiandesk/svc/trust"
)

// Phone 是一部用 PIN 配对过的 iPhone（官方 Moonlight）。连接时证书指纹和 WhoIs 用户编号都要对上（design.md 安全设计 S5）。
type Phone struct {
	ID       string `json:"id"`        // 配对编号，UUID v4
	Name     string `json:"name"`      // Moonlight 上报的设备名，只用于显示
	SHA256   string `json:"sha256"`    // 手机客户端证书指纹，64 位小写十六进制
	PersonID string `json:"person_id"` // 配对时对手机组网地址 WhoIs 得到的用户编号
	PairedAt string `json:"paired_at"` // RFC 3339
}

// Phones 是 trust.json 里的已配对 iPhone。并发安全。Path 为空时只在内存（单测）。
type Phones struct {
	path string
	mu   sync.Mutex
	list []Phone
}

// LoadPhones 读 trust.json 的 paired_phones；文件不存在时是空的。
func LoadPhones(path string) (*Phones, error) {
	p := &Phones{path: path}
	raw, err := trust.Read(path)
	if err != nil {
		return nil, err
	}
	if b, ok := raw["paired_phones"]; ok {
		if err := json.Unmarshal(b, &p.list); err != nil {
			return nil, fmt.Errorf("trust.json 的 paired_phones 损坏: %w", err)
		}
	}
	return p, nil
}

// List 返回全部已配对 iPhone 的副本，按配对先后。
func (p *Phones) List() []Phone {
	p.mu.Lock()
	defer p.mu.Unlock()
	return append([]Phone(nil), p.list...)
}

// ByFingerprint 找证书指纹对得上的那部。
func (p *Phones) ByFingerprint(sha256 string) (Phone, bool) {
	p.mu.Lock()
	defer p.mu.Unlock()
	for _, ph := range p.list {
		if ph.SHA256 == sha256 {
			return ph, true
		}
	}
	return Phone{}, false
}

// Add 记下一部新配对的 iPhone 并存盘。同一张证书再配对一次（用户在 Moonlight 里删了重加）替换旧的那条。
func (p *Phones) Add(ph Phone) error {
	p.mu.Lock()
	defer p.mu.Unlock()
	next := []Phone{}
	for _, old := range p.list {
		if old.SHA256 != ph.SHA256 {
			next = append(next, old)
		}
	}
	return p.saveLocked(append(next, ph))
}

// Remove 取消一部的配对并存盘；不存在时 ok 为 false。
func (p *Phones) Remove(id string) (Phone, bool, error) {
	p.mu.Lock()
	defer p.mu.Unlock()
	for i, ph := range p.list {
		if ph.ID == id {
			next := append(append([]Phone{}, p.list[:i]...), p.list[i+1:]...)
			return ph, true, p.saveLocked(next)
		}
	}
	return Phone{}, false, nil
}

// saveLocked 先写盘再换内存里的名单：写不进去时名单不变，界面不会显示一个重启就没了的配对。
func (p *Phones) saveLocked(list []Phone) error {
	if err := trust.Put(p.path, "paired_phones", list); err != nil {
		return err
	}
	p.list = list
	return nil
}
