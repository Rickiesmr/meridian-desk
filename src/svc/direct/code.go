// Package direct 是公网 IPv6 直连（R-036，docs/adr/0002-公网直连.md）用到的小件：连接码、PIN、TLS、找本机公网地址。
// 直连不经 Tailscale：被控端在公网固定 IPv6 地址上开一个设备间协议入口（端口 47911），传输自己加 TLS。
// 认人靠两样：连接码里带被控端证书指纹（控制端据此认对方，冒充的拿不出这张证书的私钥），
// 请求里带被控端当前的 PIN（被控端据此认“拿到了码的人”；总是允许过的人凭他的客户端证书免 PIN）。
package direct

import (
	"encoding/base32"
	"encoding/binary"
	"errors"
	"net/netip"
	"strings"
)

// Port 是公网直连入口的端口（TCP）。和组网里的设备间协议 47910 隔开：两个入口的规则不同（直连只放请求控制那几个方法）。
const Port = 47911

// Code 是一个连接码的内容：被控端的公网 IPv6 地址、入口端口、证书指纹前 16 字节。
type Code struct {
	Addr netip.Addr
	Port uint16
	FP   [16]byte
}

// prefix 让人一眼认出这是本软件的连接码，版本号 1 留着以后换格式。
const prefix = "MD1"

var enc = base32.StdEncoding.WithPadding(base32.NoPadding)

// ErrCode 是连接码解不开（复制漏了、多了、不是本软件的码）。
var ErrCode = errors.New("连接码不对")

// String 编成“MD1-XXXXX-XXXXX-…”：34 字节 base32 是 55 个字符，每 5 个一组，念出来、抄下来都不容易错位。
func (c Code) String() string {
	b := make([]byte, 0, 34)
	a := c.Addr.As16()
	b = append(b, a[:]...)
	b = binary.BigEndian.AppendUint16(b, c.Port)
	b = append(b, c.FP[:]...)
	s := enc.EncodeToString(b)
	var out strings.Builder
	out.WriteString(prefix)
	for i := 0; i < len(s); i += 5 {
		out.WriteByte('-')
		out.WriteString(s[i:min(i+5, len(s))])
	}
	return out.String()
}

// Parse 解连接码。大小写、空格、横线都不讲究（聊天软件里转来转去会变），地址必须是公网 IPv6 单播或回环（回环只有测试用得到）。
func Parse(s string) (Code, error) {
	s = strings.ToUpper(strings.NewReplacer(" ", "", "-", "", "\n", "", "\r", "", "\t", "").Replace(s))
	if !strings.HasPrefix(s, prefix) {
		return Code{}, ErrCode
	}
	b, err := enc.DecodeString(s[len(prefix):])
	if err != nil || len(b) != 34 {
		return Code{}, ErrCode
	}
	var c Code
	c.Addr = netip.AddrFrom16([16]byte(b[:16]))
	c.Port = binary.BigEndian.Uint16(b[16:18])
	copy(c.FP[:], b[18:])
	if c.Port == 0 || c.Addr.Is4In6() || !(c.Addr.IsGlobalUnicast() || c.Addr.IsLoopback()) {
		return Code{}, ErrCode
	}
	return c, nil
}
