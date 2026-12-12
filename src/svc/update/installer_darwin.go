// Mac 上装新版本：系统的 installer 装 pkg（R-014，K-12；需求 003 R-041 Mac 也在本机设置里更新）。
package update

import (
	"fmt"
	"os"
	"os/exec"
	"path/filepath"
	"syscall"
)

// RunInstaller 用系统的 installer 装新版本 pkg。pkg 的安装前脚本会卸下本服务的 LaunchDaemon（本服务随之退出），
// 所以 installer 要能在本服务死后自己跑完：
//   - 放进新会话（Setsid），launchd 收掉本服务的进程组时不会连它一起收掉；
//   - 输出写进下载目录里的日志文件，不接管道：管道的读端随本服务关掉后，installer 再打一行进度就会被 SIGPIPE 杀掉，
//     停在装了一半的状态（0.1.20～0.1.31 的写法 CombinedOutput 就有这个问题，那时 Mac 版没开自动更新，没走到）。
//
// 本服务被停掉时这个调用不会返回；装好后安装后脚本重新登记、启动三个组件并打开主界面。日志只有 root 能读。
func RunInstaller(path string, f *os.File, _ string) error {
	logPath := filepath.Join(filepath.Dir(path), "install.log")
	log, err := os.OpenFile(logPath, os.O_CREATE|os.O_WRONLY|os.O_TRUNC, 0o600)
	if err != nil {
		return fmt.Errorf("建安装日志: %w", err)
	}
	defer log.Close()
	cmd := exec.Command("/usr/sbin/installer", "-pkg", path, "-target", "/", "-verboseR")
	cmd.Stdout, cmd.Stderr = log, log
	cmd.SysProcAttr = &syscall.SysProcAttr{Setsid: true}
	if err := cmd.Run(); err != nil {
		return fmt.Errorf("安装程序出错（日志 %s）: %w", logPath, err)
	}
	return nil
}
