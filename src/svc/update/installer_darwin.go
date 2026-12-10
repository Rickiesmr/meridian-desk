// Mac 上装新版本：系统的 installer 装 pkg（R-014，K-12；Mac 安装包随后做，真机验）。
package update

import (
	"fmt"
	"os"
	"os/exec"
	"syscall"
)

// RunInstaller 用系统的 installer 装新版本 pkg。pkg 的安装后脚本会重载 LaunchDaemon（本服务随之退出），
// 所以 installer 放进新会话（Setsid），launchd 收掉本服务的进程组时不会连它一起收掉。
func RunInstaller(path string, f *os.File, _ string) error {
	cmd := exec.Command("/usr/sbin/installer", "-pkg", path, "-target", "/")
	cmd.SysProcAttr = &syscall.SysProcAttr{Setsid: true}
	if out, err := cmd.CombinedOutput(); err != nil {
		return fmt.Errorf("安装程序出错: %w: %s", err, out)
	}
	return nil
}
