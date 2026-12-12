// Mac 上是否开着 Tailscale 官方客户端（D-11；需求 003 R-041）。
// 2026-12-12 用户的 Mac 同时开着官方客户端和 Meridian Desk：官方的网卡把整段 100.x 路由（包括我们组网里各台电脑的地址）
// 都揽过去，别的电脑连这台 Mac 时回包走错网卡，Windows 的设备列表里就看不到这台 Mac。向导第 1 步本该提示先退出官方客户端，
// 但 Mac 上一直没做检测（当作没有）。
package guard

import "os/exec"

// officialProcesses 是官方客户端里持有网卡的进程：官网下载版的系统扩展、App Store 版的网络扩展、命令行装的 tailscaled。
// 菜单栏里的 Tailscale 只是界面，退出它时网络扩展跟着停。我们自己的组网在 meridiandesk-svc 进程里，不会被认成官方的。
var officialProcesses = []string{"io.tailscale.ipn.macsys.network-extension", "IPNExtension", "tailscaled"}

// OfficialClientRunning 看上面几个进程有没有在跑（pgrep 按进程名精确匹配）。查询失败当作没有：宁可漏提示，也不能把向导卡在第 1 步。
func OfficialClientRunning() bool {
	for _, name := range officialProcesses {
		if exec.Command("/usr/bin/pgrep", "-x", name).Run() == nil {
			return true
		}
	}
	return false
}
