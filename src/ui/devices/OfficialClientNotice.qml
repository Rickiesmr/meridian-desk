// 设备页列表顶上的“官方 Tailscale 也开着”提醒（D-11、R-041，bugfix.md 2026-12-31）。
// 两个组网会抢同一段地址的路由，官方的一占，别的电脑连这台时回包走错网卡，它们的列表里就看不到这台。
// 首次向导里提示过一次，但用户常常是装好以后才又打开官方的，所以设备页也要一直提醒，退出官方的后自己消失。
import QtQuick
import meridiandesk.theme
import "../base"

// 只在 Windows 上出现：Mac 上两个能同时开着（D-11 2026-12-31 放开，组网服务在 Mac 上不再报 official_client_running）。
OdCallout {
    tone: Theme.orange
    title: qsTr("这台电脑还开着官方 Tailscale")
    body: qsTr("它会占住去别的电脑的路，别的电脑可能看不到、连不上这台。退出官方 Tailscale 就好，Meridian Desk 自己带组网，不需要它。")
}
