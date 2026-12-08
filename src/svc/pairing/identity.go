// Package pairing 管推流服务端身份（证书、私钥、uniqueid）；iPhone PIN 配对在 K-11 加进来（design.md「组网服务的模块」pairing/）。
//
// 为什么由组网服务持有而不是推流进程自己存：Mac 推流进程是登录用户身份，读不了 System 钥匙串（单向门 U-11，评审 G4）；
// 推流进程每次启动经 hostctl.GetServerIdentity 取，只在内存里用。
// 为什么 uniqueid 也由这里保存：实验 E5 发现 Sunshine 不配对就不保存它，每次重启都变，控制端会当成另一台电脑。
package pairing

import (
	"crypto/rand"
	"crypto/rsa"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/json"
	"encoding/pem"
	"fmt"
	"math/big"
	"strings"
	"time"
)

// Identity 是推流服务端身份。KeyPEM 是高敏感数据：不进日志（design.md「本机数据」敏感度“高”）。
type Identity struct {
	CertPEM  string `json:"cert_pem"`
	KeyPEM   string `json:"key_pem"`
	UniqueID string `json:"unique_id"`
}

// SecretStore 存一小段机密：Win 用 DPAPI（机器范围）加密文件，Mac 用 System 钥匙串；测试构建用普通文件。
// Get 在还没有存过时返回 (nil, nil)。
type SecretStore interface {
	Get() ([]byte, error)
	Put([]byte) error
}

// LoadIdentity 读推流服务端身份；还没有（首次运行、用户“重置推流证书”后）就生成一份存起来。
func LoadIdentity(s SecretStore) (Identity, error) {
	b, err := s.Get()
	if err != nil {
		return Identity{}, fmt.Errorf("读推流服务端身份：%w", err)
	}
	if b != nil {
		var id Identity
		if err := json.Unmarshal(b, &id); err == nil && id.CertPEM != "" && id.KeyPEM != "" && id.UniqueID != "" {
			return id, nil
		}
		// 内容坏了就重新生成：控制端每次开流都从 Allowed 拿最新证书，换证书不影响连接（design.md 证书轮换一行）。
	}
	id, err := NewIdentity(time.Now())
	if err != nil {
		return Identity{}, err
	}
	b, _ = json.Marshal(id)
	if err := s.Put(b); err != nil {
		return Identity{}, fmt.Errorf("保存推流服务端身份：%w", err)
	}
	return id, nil
}

// NewIdentity 生成一份新身份。证书格式照 Sunshine 自己生成的（crypto::gen_creds）：RSA 2048 自签名、20 年，
// 因为 moonlight 和官方 Moonlight（iPhone）只认这种。
func NewIdentity(now time.Time) (Identity, error) {
	key, err := rsa.GenerateKey(rand.Reader, 2048)
	if err != nil {
		return Identity{}, err
	}
	serial, err := rand.Int(rand.Reader, new(big.Int).Lsh(big.NewInt(1), 62))
	if err != nil {
		return Identity{}, err
	}
	tpl := &x509.Certificate{
		SerialNumber: serial,
		Subject:      pkix.Name{CommonName: "Sunshine Gamestream Host"},
		NotBefore:    now.Add(-time.Hour),
		NotAfter:     now.AddDate(20, 0, 0),
	}
	der, err := x509.CreateCertificate(rand.Reader, tpl, tpl, &key.PublicKey, key)
	if err != nil {
		return Identity{}, err
	}
	kder, err := x509.MarshalPKCS8PrivateKey(key)
	if err != nil {
		return Identity{}, err
	}
	u := make([]byte, 16)
	if _, err := rand.Read(u); err != nil {
		return Identity{}, err
	}
	u[6] = u[6]&0x0f | 0x40
	u[8] = u[8]&0x3f | 0x80
	return Identity{
		CertPEM:  string(pem.EncodeToMemory(&pem.Block{Type: "CERTIFICATE", Bytes: der})),
		KeyPEM:   string(pem.EncodeToMemory(&pem.Block{Type: "PRIVATE KEY", Bytes: kder})),
		UniqueID: strings.ToUpper(fmt.Sprintf("%x-%x-%x-%x-%x", u[0:4], u[4:6], u[6:8], u[8:10], u[10:])),
	}, nil
}
