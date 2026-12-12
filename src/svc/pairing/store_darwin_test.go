// 钥匙串存放（store_darwin.go）在真钥匙串上的往返测试：用临时钥匙串，不用 root，不碰 System 钥匙串。
package pairing

import (
	"bytes"
	"crypto/rand"
	"os/exec"
	"path/filepath"
	"testing"
)

func TestKeychainStoreLongSecret(t *testing.T) {
	kc := filepath.Join(t.TempDir(), "meridiandesk-test.keychain")
	if out, err := exec.Command("/usr/bin/security", "create-keychain", "-p", "test", kc).CombinedOutput(); err != nil {
		t.Fatalf("建临时钥匙串：%v %s", err, out)
	}
	t.Cleanup(func() { _ = exec.Command("/usr/bin/security", "delete-keychain", kc).Run() })
	old := keychainPath
	keychainPath = kc
	t.Cleanup(func() { keychainPath = old })

	s := KeychainStore("meridiandesk-test-identity")
	if got, err := s.Get(); err != nil || got != nil {
		t.Fatalf("还没存时应返回 (nil, nil)，得到 %v %v", got, err)
	}
	// 推流身份（证书加私钥）约两三千字节；转成十六进制后超过 security -i 一行的上限，0.1.20 就是在这里失败的
	for _, size := range []int{10, 1499, 1500, 1501, 5000} {
		secret := make([]byte, size)
		_, _ = rand.Read(secret)
		if err := s.Put(secret); err != nil {
			t.Fatalf("存 %d 字节：%v", size, err)
		}
		got, err := s.Get()
		if err != nil || !bytes.Equal(got, secret) {
			t.Fatalf("存 %d 字节后读回不一致：err=%v 长度=%d", size, err, len(got))
		}
	}
}

// T-R403-2：0.1.33 及以前存在旧名字（onedesk）下的推流身份，升级后读得到，并抄到新名字下。
func TestKeychainStoreReadsLegacy(t *testing.T) {
	kc := filepath.Join(t.TempDir(), "legacy-test.keychain")
	if out, err := exec.Command("/usr/bin/security", "create-keychain", "-p", "test", kc).CombinedOutput(); err != nil {
		t.Fatalf("建临时钥匙串：%v %s", err, out)
	}
	t.Cleanup(func() { _ = exec.Command("/usr/bin/security", "delete-keychain", kc).Run() })
	old := keychainPath
	keychainPath = kc
	t.Cleanup(func() { keychainPath = old })

	secret := make([]byte, 3000)
	_, _ = rand.Read(secret)
	// 用旧版本的写法写一份：服务名和账户名都是旧代号
	legacy := KeychainStore("onedesk-test-identity")
	if err := legacy.putAs(secret, legacyAccount); err != nil {
		t.Fatal(err)
	}
	s := KeychainStore("meridiandesk-test-identity")
	if got, err := s.Get(); err != nil || !bytes.Equal(got, secret) {
		t.Fatalf("没读到旧名字下的身份：err=%v 长度=%d", err, len(got))
	}
	if got, err := s.getAs(string(s), keychainAccount); err != nil || !bytes.Equal(got, secret) {
		t.Fatalf("没抄到新名字下：err=%v", err)
	}
}
