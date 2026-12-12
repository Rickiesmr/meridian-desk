// Mac 锁屏判定用的 plist 解析（system_darwin.go 的 console 调它）。放在不分平台的文件里，好在任何系统上跑单元测试。
package guard

import "meridiandesk/svc/plistx"

// screenLocked 读 ioreg -n Root -d1 -a 的输出：根节点的 IOConsoleLocked 为真，或 IOConsoleUsers 里
// kCGSSessionOnConsoleKey 为真的那个用户带 CGSSessionScreenIsLocked，就是锁屏。读不懂按没锁算（要等提示条，不会跳过）。
func screenLocked(plist []byte) bool {
	root, err := plistx.Decode(plist)
	if err != nil {
		return false
	}
	top, _ := root.(map[string]any)
	if locked, _ := top["IOConsoleLocked"].(bool); locked {
		return true
	}
	users, _ := top["IOConsoleUsers"].([]any)
	for _, u := range users {
		m, _ := u.(map[string]any)
		if on, _ := m["kCGSSessionOnConsoleKey"].(bool); on {
			locked, _ := m["CGSSessionScreenIsLocked"].(bool)
			return locked
		}
	}
	return false
}
