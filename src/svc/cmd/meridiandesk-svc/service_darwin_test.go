// 组网服务的 LaunchDaemon 描述文件（service_darwin.go）：launchd 按它决定给多少处理器时间。
package main

import (
	"os"
	"os/exec"
	"path/filepath"
	"reflect"
	"testing"

	"meridiandesk/svc/plistx"
)

func TestDaemonPlist(t *testing.T) {
	path := filepath.Join(t.TempDir(), "daemon.plist")
	exe := "/Applications/Meridian Desk.app/Contents/MacOS/meridiandesk-svc"
	if err := writeDaemonPlist(path, exe); err != nil {
		t.Fatal(err)
	}
	if out, err := exec.Command("/usr/bin/plutil", "-lint", path).CombinedOutput(); err != nil {
		t.Fatalf("launchd 读不了：%s", out)
	}
	b, err := os.ReadFile(path)
	if err != nil {
		t.Fatal(err)
	}
	got, err := plistx.Decode(b)
	if err != nil {
		t.Fatal(err)
	}
	want := map[string]any{"Label": daemonLabel, "ProgramArguments": []any{exe}, "RunAtLoad": true, "KeepAlive": true,
		"ProcessType": "Interactive"}
	if !reflect.DeepEqual(got, want) {
		t.Fatalf("描述文件是\n%v\n应为\n%v", got, want)
	}
}
