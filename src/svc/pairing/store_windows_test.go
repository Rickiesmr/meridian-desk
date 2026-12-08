// DPAPI 存储的单元测试：落盘不含明文、能原样解开。
package pairing

import (
	"bytes"
	"os"
	"path/filepath"
	"testing"
)

// DPAPI 加密后文件里不能有明文，解开要和原来一样。
func TestDPAPIStoreRoundTrip(t *testing.T) {
	p := filepath.Join(t.TempDir(), "id.bin")
	s := DPAPIStore(p)
	if b, err := s.Get(); err != nil || b != nil {
		t.Fatalf("没存过应返回 nil：%v %v", b, err)
	}
	secret := []byte(`{"key_pem":"-----BEGIN PRIVATE KEY-----"}`)
	if err := s.Put(secret); err != nil {
		t.Fatal(err)
	}
	raw, _ := os.ReadFile(p)
	if bytes.Contains(raw, []byte("PRIVATE KEY")) {
		t.Fatal("文件里有明文私钥")
	}
	got, err := s.Get()
	if err != nil || !bytes.Equal(got, secret) {
		t.Fatalf("解开不一致：%q %v", got, err)
	}
}
