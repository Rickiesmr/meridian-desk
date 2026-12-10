//go:build !windows && !darwin

// Win、Mac 以外没有安装包：让 go vet 在 Linux 的 CI 上也编得过。
package update

import (
	"errors"
	"os"
)

// RunInstaller 在 Win、Mac 以外的系统上没有安装包（本软件只发这两个平台）。
func RunInstaller(string, *os.File, string) error { return errors.New("这个系统没有安装包") }
