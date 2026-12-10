// Win 上的下载目录和校验句柄（R-014，design.md 3e「自动更新」：只有 SYSTEM / 管理员能写、同一句柄验完再装）。
package update

import (
	"os"
	"unsafe"

	"golang.org/x/sys/windows"
)

// dirSDDL：只有 SYSTEM 和管理员组能读写，不继承上层 ProgramData 的“普通用户可建文件”（D:P 不继承）。
const dirSDDL = "D:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)"

// secureDir 删掉 dir 再按 dirSDDL 新建。不复用已有目录：普通用户可能事先建好它、放进自己能改的文件或链接。
func secureDir(dir string) error {
	if err := os.RemoveAll(dir); err != nil {
		return err
	}
	sd, err := windows.SecurityDescriptorFromString(dirSDDL)
	if err != nil {
		return err
	}
	p, err := windows.UTF16PtrFromString(dir)
	if err != nil {
		return err
	}
	return windows.CreateDirectory(p, &windows.SecurityAttributes{Length: uint32(unsafe.Sizeof(windows.SecurityAttributes{})), SecurityDescriptor: sd})
}

// openLocked 只读打开 path，只许别人读、不许写和删（FILE_SHARE_READ）：校验完到安装程序读完之间文件换不掉。
// 安装程序（msiexec）也是只读打开，和这个句柄不冲突。
func openLocked(path string) (*os.File, error) {
	p, err := windows.UTF16PtrFromString(path)
	if err != nil {
		return nil, err
	}
	h, err := windows.CreateFile(p, windows.GENERIC_READ, windows.FILE_SHARE_READ, nil, windows.OPEN_EXISTING, windows.FILE_ATTRIBUTE_NORMAL, 0)
	if err != nil {
		return nil, err
	}
	return os.NewFile(uintptr(h), path), nil
}
