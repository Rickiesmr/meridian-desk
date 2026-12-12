//go:build windows

// 组网服务启动时结束上一个服务留下的推流进程（host_windows.go endProcesses；2026-12-11 两个推流进程抢端口）。
package main

import (
	"os"
	"os/exec"
	"path/filepath"
	"testing"
	"time"
)

// 把系统自带的 ping 拷成一个专用名字跑起来，endProcesses 按名字（不分大小写）结束它，别的进程不碰。
func TestEndProcesses(t *testing.T) {
	name := "meridiandesk-endtest-host.exe"
	exe := filepath.Join(t.TempDir(), name)
	src, err := os.ReadFile(filepath.Join(os.Getenv("SystemRoot"), "System32", "PING.EXE"))
	if err != nil {
		t.Skip("没有 ping.exe：", err)
	}
	if err := os.WriteFile(exe, src, 0o755); err != nil {
		t.Fatal(err)
	}
	cmd := exec.Command(exe, "-n", "60", "127.0.0.1")
	if err := cmd.Start(); err != nil {
		t.Fatal(err)
	}
	done := make(chan error, 1)
	go func() { done <- cmd.Wait() }()
	time.Sleep(300 * time.Millisecond)

	n, err := endProcesses("MERIDIANDESK-ENDTEST-HOST.EXE")
	if err != nil || n != 1 {
		t.Fatalf("结束了 %d 个，err=%v；应为 1 个", n, err)
	}
	select {
	case <-done:
	case <-time.After(5 * time.Second):
		_ = cmd.Process.Kill()
		t.Fatal("进程没被结束")
	}
	if n, err := endProcesses(name); err != nil || n != 0 {
		t.Fatalf("没有这种进程时结束了 %d 个，err=%v", n, err)
	}
}
