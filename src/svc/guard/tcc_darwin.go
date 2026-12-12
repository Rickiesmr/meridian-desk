// Mac 上自动清掉推流进程失效的隐私授权（需求 003 R-041）。
// 2026-12-12 用户真机：0.1.22 及以前推流进程是临时签名，系统把辅助功能授权记在那一版程序的指纹上；升级后开关看着是开的，
// 新程序却不算授权，只能在系统设置里删掉条目重授权。用户要求软件自动清，不让他敲命令。
// 组网服务以 root 运行，tccutil reset 能清系统级的授权记录；清完重拉推流进程，它启动时向系统登记，系统重新弹授权提示。
package guard

import (
	"fmt"
	"os"
	"os/exec"
	"strings"
)

// hostBundleID 是推流进程（Meridian Desk Host.app）的包标识，授权记录按它存。
const hostBundleID = "com.meridiandesk.host"

// PermissionReset 返回一个函数：推流进程回报某项权限没有时，每个版本最多清一次那几项的授权记录，返回清了哪几项。
// marker 文件记已经清过的版本：没授权的记录（新装时系统登记的关着的条目）清掉也无害，但同一版本反复清，
// 会让用户在系统设置里刚看到的条目消失。这一版的推流进程用固定证书签名，授权一次以后升级都算数，所以一版清一次就够。
// 只清没生效的那几项，已经生效的不碰。
func PermissionReset(marker, version string) func(screen, ax bool) ([]string, error) {
	return func(screen, ax bool) ([]string, error) {
		if b, err := os.ReadFile(marker); err == nil && strings.TrimSpace(string(b)) == version {
			return nil, nil
		}
		var services []string
		if !ax {
			services = append(services, "Accessibility")
		}
		if !screen {
			services = append(services, "ScreenCapture")
		}
		for _, s := range services {
			if out, err := exec.Command("/usr/bin/tccutil", "reset", s, hostBundleID).CombinedOutput(); err != nil {
				return nil, fmt.Errorf("tccutil reset %s: %v: %s", s, err, strings.TrimSpace(string(out)))
			}
		}
		// 记下来再返回：写不成也已经清过了，下次最多再清一次
		return services, os.WriteFile(marker, []byte(version), 0o600)
	}
}
