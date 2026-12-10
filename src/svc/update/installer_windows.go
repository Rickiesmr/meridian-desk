// Win 上装新版本：msiexec 静默安装（R-014，K-12）。
package update

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
)

// RunInstaller 用 msiexec 静默装新版本（安装包的 MajorUpgrade 先卸旧版：停掉并替换本服务，再装新版、启动服务）。
// f 是校验过的只读句柄，msiexec 跑完前一直开着；本服务被安装程序停掉时这个调用不会返回，句柄随进程关闭，
// 那时 msiexec 已经打开了安装包。安装日志写在下载目录（只有 SYSTEM / 管理员能读）。
func RunInstaller(path string, f *os.File, _ string) error {
	log := filepath.Join(filepath.Dir(path), "install.log")
	cmd := exec.Command(filepath.Join(os.Getenv("SystemRoot"), "System32", "msiexec.exe"), "/i", path, "/qn", "/norestart", "/l*v", log)
	if err := cmd.Run(); err != nil {
		return fmt.Errorf("安装程序出错（日志 %s）: %w", log, err)
	}
	return nil
}
