//go:build !windows

// Mac 上的下载目录和校验句柄（R-014，design.md 3e「自动更新」：只有 root 能写）。
package update

import (
	"fmt"
	"os"
	"syscall"
)

// secureDir 删掉 dir 再新建成只有 root 能进（0700）。上层 /Library/Application Support/meridiandesk 本来就只有 root 能写。
func secureDir(dir string) error {
	if err := os.RemoveAll(dir); err != nil {
		return err
	}
	if err := os.Mkdir(dir, 0o700); err != nil {
		return err
	}
	fi, err := os.Lstat(dir)
	if err != nil {
		return err
	}
	if st, ok := fi.Sys().(*syscall.Stat_t); ok && st.Uid != uint32(os.Geteuid()) {
		return fmt.Errorf("下载目录 %s 的主人不是本程序", dir)
	}
	return nil
}

// openLocked 只读打开 path。Unix 没有强制的共享锁，靠目录只有 root 能写保证校验后换不掉。
func openLocked(path string) (*os.File, error) { return os.Open(path) }
