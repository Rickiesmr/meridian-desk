//go:build windows

package main

import (
	"path/filepath"

	"meridiandesk/svc/pairing"
)

// identityStore 是推流服务端身份的存放处：服务数据目录里的 DPAPI（机器范围）加密文件（design.md「本机数据」）。
func identityStore(dir string) pairing.SecretStore {
	return pairing.DPAPIStore(filepath.Join(dir, "stream-identity.bin"))
}
