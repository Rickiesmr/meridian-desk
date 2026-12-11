// 公网直连的 TLS（R-036）：两边都用推流证书（pairing.Identity）当 TLS 证书，不走 CA。
// 控制端按连接码里的证书指纹钉住被控端，被控端要求客户端证书并按它的指纹认人（PersonID）。只用 TLS 1.3。
package direct

import (
	"bytes"
	"crypto/sha256"
	"crypto/tls"
	"crypto/x509"
	"encoding/hex"
	"errors"
)

// ErrCertMismatch 是对方的证书指纹和连接码里的不一样（连错了电脑，或有人冒充）。
var ErrCertMismatch = errors.New("对方证书和连接码对不上")

// Fingerprint 是证书（DER）的 SHA-256。
func Fingerprint(der []byte) [32]byte { return sha256.Sum256(der) }

// CodeFP 是连接码里放的指纹：SHA-256 的前 16 字节（128 位，冒充者要撞出同样前缀的证书做不到），码短一半。
func CodeFP(der []byte) [16]byte {
	f := Fingerprint(der)
	return [16]byte(f[:16])
}

// PersonID 是经公网直连来的人在本机的编号：“direct:”加他客户端证书指纹的前 16 个十六进制字符。
// 总是允许名单、连接记录按它认人；和组网用户编号不会撞（组网的是纯数字或 Tailscale 的编号）。
func PersonID(der []byte) string {
	f := Fingerprint(der)
	return "direct:" + hex.EncodeToString(f[:8])
}

// IsPerson 说这个人员编号是不是经公网直连来的。
func IsPerson(id string) bool { return len(id) > 7 && id[:7] == "direct:" }

// ServerConfig 是被控端入口的 TLS：出示本机证书，要求对方也出示一张（不验签发者，只拿它的指纹当身份）。
func ServerConfig(certPEM, keyPEM string) (*tls.Config, error) {
	cert, err := tls.X509KeyPair([]byte(certPEM), []byte(keyPEM))
	if err != nil {
		return nil, err
	}
	return &tls.Config{Certificates: []tls.Certificate{cert}, ClientAuth: tls.RequireAnyClientCert, MinVersion: tls.VersionTLS13}, nil
}

// ClientConfig 是控制端连对方入口的 TLS：出示本机证书；对方证书不按 CA 验（自签的），只核对指纹前缀是不是连接码里的那个。
// 跳过默认验证是有意的：信任来自连接码（被控端主人亲手给的），不来自 CA。
func ClientConfig(certPEM, keyPEM string, want [16]byte) (*tls.Config, error) {
	cert, err := tls.X509KeyPair([]byte(certPEM), []byte(keyPEM))
	if err != nil {
		return nil, err
	}
	return &tls.Config{Certificates: []tls.Certificate{cert}, MinVersion: tls.VersionTLS13,
		InsecureSkipVerify: true, //nolint:gosec // 下面按连接码里的指纹核对，见函数说明
		VerifyPeerCertificate: func(raw [][]byte, _ [][]*x509.Certificate) error {
			if len(raw) == 0 {
				return ErrCertMismatch
			}
			got := CodeFP(raw[0])
			if !bytes.Equal(got[:], want[:]) {
				return ErrCertMismatch
			}
			return nil
		}}, nil
}
