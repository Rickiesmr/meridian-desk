//go:build windows

// 组网服务自己的优先级（service_windows.go raisePriority）。
package main

import (
	"os"
	"os/exec"
	"path/filepath"
	"testing"

	"golang.org/x/sys/windows"
)

func priorityClass(t *testing.T, p windows.Handle) uint32 {
	t.Helper()
	c, err := windows.GetPriorityClass(p)
	if err != nil {
		t.Fatal(err)
	}
	return c
}

func TestRaisePriority(t *testing.T) {
	self := windows.CurrentProcess()
	old := priorityClass(t, self)
	t.Cleanup(func() { _ = windows.SetPriorityClass(self, old) })
	if err := raisePriority(); err != nil {
		t.Fatal(err)
	}
	if c := priorityClass(t, self); c != windows.ABOVE_NORMAL_PRIORITY_CLASS {
		t.Fatalf("优先级是 %#x，应为高于正常", c)
	}
	// 服务拉起的推流进程、安装包不跟着提高：推流进程自己管自己的优先级（开流时提高，停流时回到正常）
	child := exec.Command(filepath.Join(os.Getenv("SystemRoot"), "System32", "PING.EXE"), "-n", "30", "127.0.0.1")
	if err := child.Start(); err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { _ = child.Process.Kill(); _ = child.Wait() })
	h, err := windows.OpenProcess(windows.PROCESS_QUERY_LIMITED_INFORMATION, false, uint32(child.Process.Pid))
	if err != nil {
		t.Fatal(err)
	}
	defer windows.CloseHandle(h)
	if c := priorityClass(t, h); c != windows.NORMAL_PRIORITY_CLASS {
		t.Fatalf("子进程的优先级是 %#x，应为正常", c)
	}
}
