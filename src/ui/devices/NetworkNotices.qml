// 设备页列表顶上的本机组网提醒：官方 Tailscale 也开着（D-11）、代理软件虚拟网卡（R-030）。两条可以同时出现，上下排。
import QtQuick
import meridiandesk.theme

Column {
    id: root

    /// 本机开着的代理软件虚拟网卡名；空时没有这条
    property alias adapter: tun.adapter
    /// 本机还开着官方 Tailscale
    property bool officialClient: false

    visible: officialClient || tun.wanted
    spacing: Theme.space2

    OfficialClientNotice { visible: root.officialClient }
    ProxyTunNotice { id: tun; width: root.width }
}
