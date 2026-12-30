// 服务日志留下哪些组网日志的测试（R-008、specs/005 R-505）：查“为什么变中继”全靠这几类行。
package main

import (
	"bytes"
	"log/slog"
	"strings"
	"testing"
)

func TestTailscaledLogKeepsPathLines(t *testing.T) {
	var buf bytes.Buffer
	logf := tailscaledLog(slog.New(slog.NewTextHandler(&buf, nil)))
	logf("绕过本机 VPN：加 %d 条、删 %d 条", 1, 0)
	logf("magicsock: home is now derp-%d", 3)
	logf("wgengine: Reconfig: configuring router")
	out := buf.String()
	for _, want := range []string{"绕过本机 VPN", "home is now derp-3"} {
		if !strings.Contains(out, want) {
			t.Errorf("日志里没有 %q：%s", want, out)
		}
	}
	if strings.Contains(out, "configuring router") {
		t.Errorf("无关的行不该写进平时的日志：%s", out)
	}
}
