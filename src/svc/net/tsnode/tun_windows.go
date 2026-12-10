//go:build windows

// 组网网卡在 Windows 上的固定编号（R-002；2026-12-11 修：装着官方 Tailscale 的电脑上服务起不来，安装卡在 80%）。
//
// 内嵌的 tailscale.com/net/tstun 在 init 里把 wintun 网卡要用的编号写死成官方客户端的
// tsconst.WintunInterfaceGUID。官方客户端装着时它的网卡一直占着这个编号，我们再建网卡就得到
// “Cannot create a file when that file already exists”，服务启动即退出（D-11 只在安装时关官方的托盘程序，
// 官方的后台服务和网卡还在）。这里换成 Meridian Desk 自己的固定编号：
//   - 固定而不是每次随机：Windows 按编号认网卡，随机的话每次启动都会多出“网络 2、网络 3”，防火墙配置文件也跟着变。
//   - 网卡类型（WintunTunnelType）仍是 "Tailscale"：netmon 靠描述里的 “Tailscale Tunnel” 把组网网卡排除在
//     “本机出口网卡”之外，改了它我们的网卡会被当成普通网卡去绑定。
//   - netmon 另有一处按官方编号排除默认路由网卡；我们不做出口节点，组网网卡上没有默认路由，不受影响。
package tsnode

import (
	"github.com/tailscale/wireguard-go/tun"
	"golang.org/x/sys/windows"

	_ "tailscale.com/net/tstun" // 先让它的 init 跑完，下面的 init 再覆盖编号（Go 按依赖顺序执行 init）
)

// wintunGUID 是 Meridian Desk 组网网卡的编号，一经发布不要改（改了老用户会多出一块网卡和一个新网络）。
const wintunGUID = "{C27C7078-53CB-44EB-A2F5-B03E11782028}"

func init() {
	guid, err := windows.GUIDFromString(wintunGUID)
	if err != nil {
		panic(err)
	}
	tun.WintunStaticRequestedGUID = &guid
}
