// Mac 上推流服务端身份存 System 钥匙串（design.md「本机数据」、docs/system/data-dictionary.md）。
package pairing

import (
	"bytes"
	"encoding/hex"
	"fmt"
	"os/exec"
	"strings"
)

// KeychainStore 存在 System 钥匙串的一条通用密码里（design.md「本机数据」），值是服务名。
// 用系统自带的 /usr/bin/security 而不是 cgo 调 Security 框架：组网服务保持纯 Go、能交叉编译。
// 机密只经标准输入（security -i）和标准输出传，不放进命令行参数——ps 能看到别的进程的参数。
type KeychainStore string

const systemKeychain = "/Library/Keychains/System.keychain"

// Get 见 SecretStore。
func (k KeychainStore) Get() ([]byte, error) {
	var out, errb bytes.Buffer
	cmd := exec.Command("/usr/bin/security", "find-generic-password", "-s", string(k), "-a", "onedesk", "-w", systemKeychain)
	cmd.Stdout, cmd.Stderr = &out, &errb
	if err := cmd.Run(); err != nil {
		if strings.Contains(errb.String(), "could not be found") {
			return nil, nil
		}
		return nil, fmt.Errorf("security find-generic-password：%v：%s", err, strings.TrimSpace(errb.String()))
	}
	return hex.DecodeString(strings.TrimSpace(out.String())) // 存十六进制，免得引号、换行在 security -i 里出问题
}

// Put 见 SecretStore。
func (k KeychainStore) Put(b []byte) error {
	var errb bytes.Buffer
	cmd := exec.Command("/usr/bin/security", "-i")
	cmd.Stdin = strings.NewReader(fmt.Sprintf("add-generic-password -U -s %s -a onedesk -w %s %s\n", k, hex.EncodeToString(b), systemKeychain))
	cmd.Stderr = &errb
	if err := cmd.Run(); err != nil || errb.Len() > 0 {
		return fmt.Errorf("security add-generic-password：%v：%s", err, strings.TrimSpace(errb.String()))
	}
	return nil
}
