//go:build windows

package main

import (
	"fmt"
	"os"
	"strings"
	"testing"
	"time"

	"github.com/tailscale/go-winio"
	"golang.org/x/sys/windows"
)

// HKLM Run 里登记的命令行取程序路径（registeredAgent 用它和对端进程的映像路径比）。
func TestCommandPath(t *testing.T) {
	cases := map[string]string{
		`"C:\Program Files\meridiandesk\meridiandesk.exe" --agent`: `C:\Program Files\meridiandesk\meridiandesk.exe`,
		`C:\meridiandesk\meridiandesk.exe --agent`:                 `C:\meridiandesk\meridiandesk.exe`,
		`"C:\没有结尾的引号`:                                              "",
	}
	for in, want := range cases {
		if got := commandPath(in); got != want {
			t.Errorf("commandPath(%q) = %q，想要 %q", in, got, want)
		}
	}
}

// 用真的命名管道连自己：握手取到的对端进程号、会话号、映像路径要和本进程一致。
func TestPipeCallerIdentity(t *testing.T) {
	name := fmt.Sprintf(`\\.\pipe\meridiandesk-test-%d`, os.Getpid())
	ln, err := winio.ListenPipe(name, nil)
	if err != nil {
		t.Fatal(err)
	}
	defer ln.Close()
	go func() {
		if c, err := winio.DialPipe(name, nil); err == nil {
			defer c.Close()
			time.Sleep(2 * time.Second)
		}
	}()
	conn, err := ln.Accept()
	if err != nil {
		t.Fatal(err)
	}
	defer conn.Close()
	_, info, err := pipeCreds{}.ServerHandshake(conn)
	if err != nil {
		t.Fatal(err)
	}
	c := info.(*pipeCaller)
	var session uint32
	if err := windows.ProcessIdToSessionId(uint32(os.Getpid()), &session); err != nil {
		t.Fatal(err)
	}
	exe, _ := os.Executable()
	if c.pid != uint32(os.Getpid()) || c.session != session || !strings.EqualFold(c.path, exe) {
		t.Fatalf("对端身份 %+v，想要 pid=%d 会话=%d 路径=%s", c, os.Getpid(), session, exe)
	}
	if c.ConsoleAgent() {
		t.Fatal("没登记的程序不能算后台模式")
	}
}
