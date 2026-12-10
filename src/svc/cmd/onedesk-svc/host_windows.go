// Win 上拉起推流进程（R-009 守护、R-011 登录界面也能连；单向门 U-11）：组网服务是 SYSTEM 服务，在会话 0；
// 推流进程要采集控制台会话的画面（含登录界面、UAC 安全桌面），所以复制自己的 SYSTEM 令牌、把会话号改成控制台会话，
// 在 winsta0\default 上启动。Sunshine 自己的服务也是这么拉 sunshine.exe 的。
package main

import (
	"errors"
	"fmt"
	"log/slog"
	"os"
	"path/filepath"
	"sync"
	"unsafe"

	"golang.org/x/sys/windows"

	"onedesk/svc/daemon"
)

// hostLauncher 返回守护用的拉起函数；组网服务旁边没有 onedesk-host.exe（开发机）时返回 nil，不守护。
func hostLauncher(log *slog.Logger) daemon.Launcher {
	exe, err := os.Executable()
	if err != nil {
		return nil
	}
	path := filepath.Join(filepath.Dir(exe), "onedesk-host.exe")
	if _, err := os.Stat(path); err != nil {
		log.Warn("没找到推流程序，不守护推流进程（开发时手动起）", "path", path)
		return nil
	}
	return func() (daemon.Process, error) { return launchInConsole(path) }
}

func launchInConsole(path string) (daemon.Process, error) {
	var self windows.Token
	if err := windows.OpenProcessToken(windows.CurrentProcess(), windows.TOKEN_ALL_ACCESS, &self); err != nil {
		return nil, fmt.Errorf("取本服务的令牌：%w", err)
	}
	defer self.Close()
	var tok windows.Token
	if err := windows.DuplicateTokenEx(self, windows.MAXIMUM_ALLOWED, nil, windows.SecurityImpersonation, windows.TokenPrimary, &tok); err != nil {
		return nil, fmt.Errorf("复制令牌：%w", err)
	}
	defer tok.Close()
	sid := windows.WTSGetActiveConsoleSessionId()
	if sid == 0xFFFFFFFF {
		return nil, errors.New("现在没有控制台会话")
	}
	// 改会话号要 SeTcbPrivilege：只有以 SYSTEM 跑的服务才有，手动以管理员起的开发版会在这里失败
	if err := windows.SetTokenInformation(tok, windows.TokenSessionId, (*byte)(unsafe.Pointer(&sid)), uint32(unsafe.Sizeof(sid))); err != nil {
		return nil, fmt.Errorf("把令牌放进控制台会话 %d：%w", sid, err)
	}
	cmd, err := windows.UTF16PtrFromString(fmt.Sprintf(`"%s"`, path))
	if err != nil {
		return nil, err
	}
	desktop, err := windows.UTF16PtrFromString(`winsta0\default`)
	if err != nil {
		return nil, err
	}
	// 工作目录设成程序所在目录：推流进程按相对路径 assets 找着色器和配置模板（Sunshine 的 SUNSHINE_ASSETS_DIR），
	// 不设的话继承本服务的工作目录 System32，装好后开流就找不到（K-12 打包时发现）
	dir, err := windows.UTF16PtrFromString(filepath.Dir(path))
	if err != nil {
		return nil, err
	}
	si := windows.StartupInfo{Cb: uint32(unsafe.Sizeof(windows.StartupInfo{})), Desktop: desktop}
	var pi windows.ProcessInformation
	if err := windows.CreateProcessAsUser(tok, nil, cmd, nil, nil, false, windows.CREATE_NO_WINDOW, nil, dir, &si, &pi); err != nil {
		return nil, fmt.Errorf("启动推流进程：%w", err)
	}
	windows.CloseHandle(pi.Thread)
	return &winProc{h: pi.Process, pid: int(pi.ProcessId)}, nil
}

// winProc 持有进程句柄直到 Wait 返回；之后 Kill 什么都不做（进程已经没了）。
type winProc struct {
	mu     sync.Mutex
	h      windows.Handle
	pid    int
	closed bool
}

func (p *winProc) Wait() error {
	_, err := windows.WaitForSingleObject(p.h, windows.INFINITE)
	var code uint32
	_ = windows.GetExitCodeProcess(p.h, &code)
	p.mu.Lock()
	windows.CloseHandle(p.h)
	p.closed = true
	p.mu.Unlock()
	if err != nil {
		return err
	}
	return fmt.Errorf("退出码 %d", code)
}

func (p *winProc) Kill() error {
	p.mu.Lock()
	defer p.mu.Unlock()
	if p.closed {
		return nil
	}
	return windows.TerminateProcess(p.h, 1)
}

func (p *winProc) PID() int { return p.pid }
