// Windows 的开机自启（R-011）：系统服务模式，以及注册 / 撤掉服务和后台模式的登录自启。
package main

import (
	"context"
	"errors"
	"flag"
	"fmt"
	"os"
	"path/filepath"
	"time"

	"golang.org/x/sys/windows"
	"golang.org/x/sys/windows/registry"
	"golang.org/x/sys/windows/svc"
	"golang.org/x/sys/windows/svc/mgr"
)

const (
	serviceName = "MeridianDesk"
	// runKey 下的 agentValue：任何用户登录后拉起主界面的后台模式（提示条、允许弹窗要在用户会话里画）。
	runKey     = `SOFTWARE\Microsoft\Windows\CurrentVersion\Run`
	agentValue = "meridiandesk-agent"
)

// runAsService：由服务控制管理器拉起时按服务协议跑 run，返回 handled=true；从命令行运行时返回 false。
func runAsService(run func(context.Context) error) (bool, error) {
	isSvc, err := svc.IsWindowsService()
	if err != nil || !isSvc {
		return false, err
	}
	_ = setRecovery()   // 设不上不影响运行，只是崩溃后不会自动拉起；下次启动再试
	_ = raisePriority() // 设不上照样能用，只是电脑忙时串流更容易卡
	return true, svc.Run(serviceName, &handler{run: run})
}

// raisePriority 把本进程的优先级提到“高于正常”。串流的每个包都要经这个进程加解密，而推流进程开流时把自己提到“高”
// （Sunshine 的 streaming_will_start）、别的软件是“正常”：不提的话，电脑一忙，画面编好了却在这里排队。
// 不提到“高”：那会和推流进程抢采集、编码的时间。
func raisePriority() error {
	return windows.SetPriorityClass(windows.CurrentProcess(), windows.ABOVE_NORMAL_PRIORITY_CLASS)
}

// setRecovery 把本服务设成崩溃后 5 秒重启（一天内前三次都重启）。install 子命令注册时设一次；从安装包装的（Win 安装包的
// ServiceInstall）由服务每次启动时自己补上：MSI 自带的失败操作表 Windows Installer SDK 自己都说不可靠（WiX 警告 WIX1149），
// 用 WiX 扩展又要多带一个依赖。SYSTEM 身份改自己的服务配置不用额外权限。
func setRecovery() error {
	m, err := mgr.Connect()
	if err != nil {
		return err
	}
	defer m.Disconnect()
	s, err := m.OpenService(serviceName)
	if err != nil {
		return err
	}
	defer s.Close()
	restart := mgr.RecoveryAction{Type: mgr.ServiceRestart, Delay: 5 * time.Second}
	return s.SetRecoveryActions([]mgr.RecoveryAction{restart, restart, restart}, uint32((24 * time.Hour).Seconds()))
}

type handler struct{ run func(context.Context) error }

// Execute 按服务协议报状态：收到停止、关机就取消 ctx，等 run 收尾再报已停止。
func (h *handler) Execute(_ []string, req <-chan svc.ChangeRequest, st chan<- svc.Status) (bool, uint32) {
	st <- svc.Status{State: svc.StartPending}
	ctx, cancel := context.WithCancel(context.Background())
	defer cancel()
	done := make(chan error, 1)
	go func() { done <- h.run(ctx) }()
	st <- svc.Status{State: svc.Running, Accepts: svc.AcceptStop | svc.AcceptShutdown}
	for {
		select {
		case c := <-req:
			switch c.Cmd {
			case svc.Interrogate:
				st <- c.CurrentStatus
			case svc.Stop, svc.Shutdown:
				st <- svc.Status{State: svc.StopPending}
				cancel()
				<-done
				return false, 0
			}
		case err := <-done:
			if err != nil {
				return false, 1 // 非 0 退出码：服务控制管理器按恢复设置重启
			}
			return false, 0
		}
	}
}

// install 注册自动启动的系统服务（SYSTEM 身份，崩溃后 5 秒重启），并可选地登记后台模式的登录自启。要管理员身份。
// 用法：meridiandesk-svc install [-agent <主界面路径>]
func install(args []string) error {
	fs := flag.NewFlagSet("install", flag.ContinueOnError)
	agent := fs.String("agent", "", "主界面程序的完整路径：登记成任何用户登录后以 --agent 启动")
	if err := fs.Parse(args); err != nil {
		return err
	}
	exe, err := os.Executable()
	if err != nil {
		return err
	}
	m, err := mgr.Connect()
	if err != nil {
		return fmt.Errorf("连服务控制管理器（要以管理员身份运行）：%w", err)
	}
	defer m.Disconnect()
	s, err := m.OpenService(serviceName)
	if err == nil {
		s.Close()
		return fmt.Errorf("服务 %s 已经注册过；先运行 meridiandesk-svc uninstall", serviceName)
	}
	s, err = m.CreateService(serviceName, exe, mgr.Config{DisplayName: "Meridian Desk", StartType: mgr.StartAutomatic,
		Description: "一体远控的组网服务：组网、被控准入、守护推流进程。停掉后这台电脑连不上也控制不了别的电脑。"})
	if err != nil {
		return err
	}
	s.Close()
	if err := setRecovery(); err != nil {
		return err
	}
	if s, err = m.OpenService(serviceName); err != nil {
		return err
	}
	defer s.Close()
	if *agent != "" {
		if err := registerAgent(*agent); err != nil {
			return err
		}
	}
	return s.Start()
}

func registerAgent(path string) error {
	abs, err := filepath.Abs(path)
	if err != nil {
		return err
	}
	k, _, err := registry.CreateKey(registry.LOCAL_MACHINE, runKey, registry.SET_VALUE)
	if err != nil {
		return err
	}
	defer k.Close()
	return k.SetStringValue(agentValue, fmt.Sprintf(`"%s" --agent`, abs))
}

// uninstall 停掉并删除服务、撤掉后台模式的登录自启。没注册过的部分跳过。
func uninstall() error {
	m, err := mgr.Connect()
	if err != nil {
		return fmt.Errorf("连服务控制管理器（要以管理员身份运行）：%w", err)
	}
	defer m.Disconnect()
	if s, err := m.OpenService(serviceName); err == nil {
		if _, err := s.Control(svc.Stop); err == nil {
			for i := 0; i < 50; i++ { // 最多等 10 秒停下
				if q, err := s.Query(); err != nil || q.State == svc.Stopped {
					break
				}
				time.Sleep(200 * time.Millisecond)
			}
		}
		err = s.Delete()
		s.Close()
		if err != nil {
			return err
		}
	}
	k, err := registry.OpenKey(registry.LOCAL_MACHINE, runKey, registry.SET_VALUE)
	if err != nil {
		return nil
	}
	defer k.Close()
	if err := k.DeleteValue(agentValue); err != nil && !errors.Is(err, registry.ErrNotExist) {
		return err
	}
	return nil
}
