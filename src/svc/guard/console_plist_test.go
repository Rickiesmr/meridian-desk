// Mac 锁屏判定（console_plist.go）的单元测试：用删减过的 ioreg 输出，按 R-012 例外的判定规则核对。
package guard

import (
	"fmt"
	"testing"
)

// ioreg -n Root -d1 -a 的输出，删到只剩判定用到的键（字段名见 macOS 的 IOKit/IOKitKeys.h、CGSession.h）。
const ioregHead = `<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>IOConsoleLocked</key>
	<%s/>
	<key>IOConsoleUsers</key>
	<array>
		<dict>
			<key>kCGSSessionOnConsoleKey</key>
			<false/>
			<key>CGSSessionScreenIsLocked</key>
			<true/>
			<key>kCGSSessionUserNameKey</key>
			<string>bob</string>
		</dict>
		<dict>
			%s
			<key>kCGSSessionOnConsoleKey</key>
			<true/>
			<key>kCGSSessionUserIDKey</key>
			<integer>501</integer>
			<key>kCGSSessionUserNameKey</key>
			<string>alice</string>
		</dict>
	</array>
	<key>IORegistryEntryName</key>
	<string>Root</string>
</dict>
</plist>
`

func TestScreenLocked(t *testing.T) {
	const lockedKey = "<key>CGSSessionScreenIsLocked</key><true/>"
	cases := []struct {
		name          string
		consoleLocked string
		userKey       string
		want          bool
	}{
		{"在控制台上的用户没锁（快速切换出去的 bob 锁着不算）", "false", "", false},
		{"在控制台上的用户锁屏", "false", lockedKey, true},
		{"根节点标了控制台锁定", "true", "", true},
	}
	for _, c := range cases {
		t.Run(c.name, func(t *testing.T) {
			got := screenLocked([]byte(fmt.Sprintf(ioregHead, c.consoleLocked, c.userKey)))
			if got != c.want {
				t.Fatalf("screenLocked = %v，想要 %v", got, c.want)
			}
		})
	}
	if screenLocked([]byte("不是 plist")) {
		t.Fatal("读不懂时要按没锁算")
	}
}
