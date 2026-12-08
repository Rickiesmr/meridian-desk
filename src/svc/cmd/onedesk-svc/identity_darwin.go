//go:build darwin

package main

import "onedesk/svc/pairing"

// identityStore 是推流服务端身份的存放处：System 钥匙串（design.md「本机数据」）。
func identityStore(string) pairing.SecretStore {
	return pairing.KeychainStore("onedesk-stream-identity")
}
