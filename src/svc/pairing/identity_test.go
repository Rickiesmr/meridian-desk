// 推流服务端身份的单元测试：生成一次、读回不变、格式合 moonlight 要求、坏了重新生成。
package pairing

import (
	"crypto/rsa"
	"crypto/tls"
	"path/filepath"
	"testing"
)

// 首次生成、再次读回同一份；证书和私钥配得上，是 RSA 2048（moonlight 只认这种）。
func TestLoadIdentityGeneratesOnceAndKeeps(t *testing.T) {
	s := FileStore(filepath.Join(t.TempDir(), "id"))
	a, err := LoadIdentity(s)
	if err != nil {
		t.Fatal(err)
	}
	b, err := LoadIdentity(s)
	if err != nil {
		t.Fatal(err)
	}
	if a != b {
		t.Fatal("第二次读到的身份和第一次不同：uniqueid 会变，控制端会当成另一台电脑")
	}
	c, err := tls.X509KeyPair([]byte(a.CertPEM), []byte(a.KeyPEM))
	if err != nil {
		t.Fatal(err)
	}
	if k, ok := c.PrivateKey.(*rsa.PrivateKey); !ok || k.N.BitLen() != 2048 {
		t.Fatalf("私钥不是 RSA 2048：%T", c.PrivateKey)
	}
	if len(a.UniqueID) != 36 {
		t.Fatalf("uniqueid 格式不对：%q", a.UniqueID)
	}
}

// 存的内容坏了就重新生成，而不是让推流进程起不来。
func TestLoadIdentityRegeneratesWhenCorrupt(t *testing.T) {
	s := FileStore(filepath.Join(t.TempDir(), "id"))
	if err := s.Put([]byte("{坏了")); err != nil {
		t.Fatal(err)
	}
	id, err := LoadIdentity(s)
	if err != nil || id.CertPEM == "" {
		t.Fatalf("没有重新生成：%v", err)
	}
}
