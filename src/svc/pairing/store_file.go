// 测试构建用的明文文件存储（发布构建不用）。
package pairing

import (
	"errors"
	"os"
)

// FileStore 把机密存成普通文件（权限 0600）。只给验收测试构建和单元测试用：发布构建用 DPAPI / 钥匙串（store_windows.go、store_darwin.go）。
type FileStore string

// Get 见 SecretStore。
func (f FileStore) Get() ([]byte, error) {
	b, err := os.ReadFile(string(f))
	if errors.Is(err, os.ErrNotExist) {
		return nil, nil
	}
	return b, err
}

// Put 见 SecretStore。
func (f FileStore) Put(b []byte) error { return os.WriteFile(string(f), b, 0o600) }
