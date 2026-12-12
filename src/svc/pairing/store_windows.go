// Win 上推流服务端身份存 DPAPI 机器范围加密文件（design.md「本机数据」、docs/system/data-dictionary.md）。
package pairing

import (
	"errors"
	"os"
	"unsafe"

	"golang.org/x/sys/windows"
)

// DPAPIStore 用 DPAPI 的机器范围（CRYPTPROTECT_LOCAL_MACHINE）加密后存文件（design.md「本机数据」）。
// 机器范围而不是用户范围：组网服务以 SYSTEM 运行，换登录用户、改用户密码后都还要能解开。
// 文件放在只有 SYSTEM 和管理员能写的服务数据目录里；本机管理员能解开——这和管理员本来就能控制组网服务一致。
type DPAPIStore string

// Get 见 SecretStore。
func (f DPAPIStore) Get() ([]byte, error) {
	b, err := os.ReadFile(string(f))
	if errors.Is(err, os.ErrNotExist) {
		return nil, nil
	}
	if err != nil {
		return nil, err
	}
	in := windows.DataBlob{Size: uint32(len(b)), Data: unsafe.SliceData(b)}
	var out windows.DataBlob
	if err := windows.CryptUnprotectData(&in, nil, nil, 0, nil, windows.CRYPTPROTECT_UI_FORBIDDEN, &out); err != nil {
		return nil, err
	}
	defer windows.LocalFree(windows.Handle(unsafe.Pointer(out.Data)))
	return append([]byte(nil), unsafe.Slice(out.Data, out.Size)...), nil
}

// Put 见 SecretStore。
func (f DPAPIStore) Put(b []byte) error {
	in := windows.DataBlob{Size: uint32(len(b)), Data: unsafe.SliceData(b)}
	var out windows.DataBlob
	if err := windows.CryptProtectData(&in, windows.StringToUTF16Ptr("meridiandesk stream identity"), nil, 0, nil,
		windows.CRYPTPROTECT_LOCAL_MACHINE|windows.CRYPTPROTECT_UI_FORBIDDEN, &out); err != nil {
		return err
	}
	defer windows.LocalFree(windows.Handle(unsafe.Pointer(out.Data)))
	return os.WriteFile(string(f), unsafe.Slice(out.Data, out.Size), 0o600)
}
