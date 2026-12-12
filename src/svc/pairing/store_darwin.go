// Mac 上推流服务端身份存 System 钥匙串（design.md「本机数据」、docs/system/data-dictionary.md）。
package pairing

import (
	"bytes"
	"encoding/hex"
	"fmt"
	"os/exec"
	"strconv"
	"strings"
)

// KeychainStore 存在 System 钥匙串的通用密码里（design.md「本机数据」），值是服务名。
// 用系统自带的 /usr/bin/security 而不是 cgo 调 Security 框架：组网服务保持纯 Go、能交叉编译。
// 机密只经标准输入（security -i）和标准输出传，不放进命令行参数——ps 能看到别的进程的参数。
type KeychainStore string

// keychainPath 是存放的钥匙串文件；单元测试换成临时钥匙串（不用 root）。
var keychainPath = "/Library/Keychains/System.keychain"

// partLen 是每一条存多少个十六进制字符。security -i 一行最多读约 4096 字节，超出的部分被当成下一条命令
// （2026-12-12 在 macOS 27.2 上实测：一行 4050 字节能读完，4100 字节被拆成两条；推流身份的证书加私钥转成十六进制后远超这个长度，
// 0.1.20 的 Mac 版组网服务因此一启动就退出）。所以拆成几条存：服务名本身那条只记“parts:N”，内容在“服务名.1”…“服务名.N”。
// 放弃把机密放进 -w 参数（ps 看得到）和改用 cgo（交叉编译不了）。
const partLen = 3000

const partsPrefix = "parts:"

// keychainAccount 是钥匙串条目的账户名；legacyAccount 是 0.1.33 及以前用的（内部代号 onedesk，specs/004 R-403）。
const (
	keychainAccount = "meridiandesk"
	legacyAccount   = "onedesk"
)

// Get 见 SecretStore。新名字下没有时读旧名字（0.1.33 及以前）下的那份，抄到新名字下再返回：升级后推流身份不变，
// 已配对的 iPhone 和其他电脑不用重新配。旧条目留着不删：抄写中途失败时还能再读一次。
func (k KeychainStore) Get() ([]byte, error) {
	b, err := k.getAs(string(k), keychainAccount)
	if err != nil || b != nil {
		return b, err
	}
	old := strings.Replace(string(k), keychainAccount, legacyAccount, 1)
	if b, err = k.getAs(old, legacyAccount); err != nil || b == nil {
		return b, err
	}
	if err := k.Put(b); err != nil {
		return nil, err
	}
	return b, nil
}

// getAs 读一个服务名、账户名下（可能分段）的机密；没有这一条时返回 nil, nil。
func (k KeychainStore) getAs(service, account string) ([]byte, error) {
	head, found, err := k.find(service, account)
	if err != nil || !found {
		return nil, err
	}
	if !strings.HasPrefix(head, partsPrefix) {
		return hex.DecodeString(head) // 只有一条的旧写法（短机密）
	}
	n, err := strconv.Atoi(strings.TrimPrefix(head, partsPrefix))
	if err != nil || n < 1 {
		return nil, fmt.Errorf("钥匙串里 %s 的分段数不对", service)
	}
	var all strings.Builder
	for i := 1; i <= n; i++ {
		part, found, err := k.find(service+"."+strconv.Itoa(i), account)
		if err != nil {
			return nil, err
		}
		if !found {
			return nil, fmt.Errorf("钥匙串里缺 %s.%d", service, i)
		}
		all.WriteString(part)
	}
	return hex.DecodeString(all.String())
}

// Put 见 SecretStore。先写各段、最后写段数，中途失败时读到的仍是旧的段数（旧内容或没有），不会读到拼了一半的。
func (k KeychainStore) Put(b []byte) error { return k.putAs(b, keychainAccount) }

// putAs 是 Put 的实现，账户名单独给：测试里用它按旧版本的写法造一份旧条目。
func (k KeychainStore) putAs(b []byte, account string) error {
	h := hex.EncodeToString(b) // 存十六进制，免得引号、换行在 security -i 里出问题
	var script strings.Builder
	n := 0
	for i := 0; i < len(h); i += partLen {
		n++
		fmt.Fprintf(&script, "add-generic-password -U -s %s -a %s -w %s %s\n", k.part(n), account, h[i:min(i+partLen, len(h))], keychainPath)
	}
	fmt.Fprintf(&script, "add-generic-password -U -s %s -a %s -w %s%d %s\n", k, account, partsPrefix, n, keychainPath)
	var errb bytes.Buffer
	cmd := exec.Command("/usr/bin/security", "-i")
	cmd.Stdin = strings.NewReader(script.String())
	cmd.Stderr = &errb
	if err := cmd.Run(); err != nil || errb.Len() > 0 {
		// 不带 security 的错误输出：它会把读不懂的那一行原样回显，里面就是机密（0.1.20 的日志里因此出现过私钥的十六进制）
		return fmt.Errorf("security add-generic-password 失败：%v（错误输出 %d 字节，可能含机密，不记内容）", err, errb.Len())
	}
	return nil
}

func (k KeychainStore) part(i int) string { return string(k) + "." + strconv.Itoa(i) }

// find 读一条通用密码。没有这一条时 found 为 false、err 为 nil。find-generic-password 的错误输出不含密码，可以记。
func (k KeychainStore) find(service, account string) (value string, found bool, err error) {
	var out, errb bytes.Buffer
	cmd := exec.Command("/usr/bin/security", "find-generic-password", "-s", service, "-a", account, "-w", keychainPath)
	cmd.Stdout, cmd.Stderr = &out, &errb
	if err := cmd.Run(); err != nil {
		if strings.Contains(errb.String(), "could not be found") {
			return "", false, nil
		}
		return "", false, fmt.Errorf("security find-generic-password：%v：%s", err, strings.TrimSpace(errb.String()))
	}
	return strings.TrimSpace(out.String()), true, nil
}
