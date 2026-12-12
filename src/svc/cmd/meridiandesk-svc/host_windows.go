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
	"strings"
	"sync"
	"unsafe"

	"golang.org/x/sys/windows"

	"meridiandesk/svc/daemon"
)

// 0.1.33 及以前的程序名，只用来结束升级前留下的旧进程。
const (
	legacyHostExe  = "onedesk-host.exe"
	legacyAgentExe = "onedesk.exe"
)

// hostLauncher 返回守护用的拉起函数；组网服务旁边没有 meridiandesk-host.exe（开发机）时返回 nil，不守护。
func hostLauncher(log *slog.Logger) daemon.Launcher {
	exe, err := os.Executable()
	if err != nil {
		return nil
	}
	path := filepath.Join(filepath.Dir(exe), "meridiandesk-host.exe")
	if _, err := os.Stat(path); err != nil {
		log.Warn("没找到推流程序，不守护推流进程（开发时手动起）", "path", path)
		return nil
	}
	// 推流进程只能有一个、而且要是这个组网服务拉起的：上一个组网服务（崩溃、被安装程序停掉）留下的推流进程
	// 认不了这个服务放行的连接，还占着一部分端口，新拉起的那个抢不到 —— 控制端就报“那台电脑没有认出这台电脑”
	// （2026-12-11 用户从公司电脑连家里电脑时遇到：0.1.5 的推流进程在升级到 0.1.6 后还在跑，和新的各占一半端口）。
	// 指令流断了时旧推流进程已经断开全部客户端（F2），结束它不会多断掉谁。
	// 0.1.33 及以前的推流进程和后台模式叫 onedesk-host.exe、onedesk.exe（specs/004）：升级上来时它们可能还在跑，
	// 旧推流进程占着端口，控制端有画面、鼠标键盘不动（2026-12-12 用户升到 0.1.34 后遇到）；旧后台模式占着文件，数据目录搬不动
	for _, name := range []string{filepath.Base(path), legacyHostExe, legacyAgentExe} {
		if n, err := endProcesses(name); err != nil {
			log.Warn("结束上一个组网服务留下的进程失败", "name", name, "err", err)
		} else if n > 0 {
			log.Warn("结束了上一个组网服务留下的进程", "name", name, "count", n)
		}
	}
	return func() (daemon.Process, error) { return launchInConsole(path) }
}

// endProcesses 结束所有映像名为 name 的进程（不分大小写，不管路径：安装程序换文件时会把在跑的旧程序挪进 Config.Msi），
// 返回结束了几个。只在组网服务启动、还没拉起自己的推流进程时调。
func endProcesses(name string) (int, error) {
	snap, err := windows.CreateToolhelp32Snapshot(windows.TH32CS_SNAPPROCESS, 0)
	if err != nil {
		return 0, fmt.Errorf("列进程：%w", err)
	}
	defer windows.CloseHandle(snap)
	var errs []error
	n := 0
	e := windows.ProcessEntry32{Size: uint32(unsafe.Sizeof(windows.ProcessEntry32{}))}
	for err = windows.Process32First(snap, &e); err == nil; err = windows.Process32Next(snap, &e) {
		if !strings.EqualFold(windows.UTF16ToString(e.ExeFile[:]), name) || e.ProcessID == uint32(os.Getpid()) {
			continue
		}
		h, err := windows.OpenProcess(windows.PROCESS_TERMINATE|windows.SYNCHRONIZE, false, e.ProcessID)
		if err != nil {
			errs = append(errs, fmt.Errorf("打开进程 %d：%w", e.ProcessID, err))
			continue
		}
		if err := windows.TerminateProcess(h, 1); err != nil {
			errs = append(errs, fmt.Errorf("结束进程 %d：%w", e.ProcessID, err))
		} else {
			// 等它真的退出、放开端口，再拉起新的；最多等 5 秒
			_, _ = windows.WaitForSingleObject(h, 5000)
			n++
		}
		windows.CloseHandle(h)
	}
	return n, errors.Join(errs...)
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
	// address_family=both：推流同时听 IPv6，公网直连（R-036）的控制端经被控端的公网 IPv6 开流。只开 IPv4 时直连的
	// 授权过了也连不上画面。谁能连到仍由防火墙规则（guard.FirewallFor）和推流授权钩子管，多听一个地址族不多放人。
	cmd, err := windows.UTF16PtrFromString(fmt.Sprintf(`"%s" address_family=both`, path))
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
