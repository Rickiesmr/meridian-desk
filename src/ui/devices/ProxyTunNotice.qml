// 设备页列表顶上的“开着代理软件虚拟网卡”提醒（R-030；2026-12-11 用户问 Clash Verge 虚拟网卡模式下的网络问题）。
// 虚拟网卡接管全部流量，组网打洞的包被送进代理，远程只能绕中继或连不上。软件不改别人的配置：给一段让组网地址
// 和 Meridian Desk 直连的设置，用户自己粘进代理软件。用户说已设置好就记下这块网卡名，同名不再提醒（换了软件、网卡名变了会再提醒）。
// 设置写法是 Clash Verge Rev 的「全局扩展覆写配置」（Merge）：route-exclude-address 让组网地址不进虚拟网卡，
// prepend-rules 让组网服务（meridiandesk-svc，打洞和中继都是它发的）和推流进程（meridiandesk-host）直连。
import QtQuick
import QtCore
import meridiandesk.theme
import meridiandesk.app
import "../base"

Rectangle {
    id: root

    /// 本机开着的代理软件虚拟网卡名（WizardModel.proxyTun）；空时不显示
    property string adapter
    /// 刚点过「复制绕开设置」：按钮文字换成“已复制”
    property bool copied: false

    readonly property string bypass: "# Meridian Desk：组网地址和 Meridian Desk 直连，不进虚拟网卡\n"
        + "tun:\n  route-exclude-address:\n    - 100.64.0.0/10\n    - fd7a:115c:a1e0::/48\n"
        + "prepend-rules:\n  - IP-CIDR,100.64.0.0/10,DIRECT,no-resolve\n  - IP-CIDR6,fd7a:115c:a1e0::/48,DIRECT,no-resolve\n"
        + "  - PROCESS-NAME,meridiandesk-svc.exe,DIRECT\n  - PROCESS-NAME,meridiandesk-host.exe,DIRECT\n"

    /// 该不该提醒。外层按它决定自己显不显示：读 visible 不行，外层藏着时它恒为假
    readonly property bool wanted: adapter !== "" && adapter !== prefs.settledAdapter

    visible: wanted
    height: visible ? col.implicitHeight + Theme.space3 * 2 : 0
    radius: Theme.radiusButton
    color: Theme.tintOrange  // 橙底 = 要用户处理（OdCallout 同一套语义色）
    onAdapterChanged: copied = false

    Settings {
        id: prefs
        category: "devices"
        /// 用户点过「已设置好，不再提示」的网卡名
        property string settledAdapter: ""
    }
    ClipboardWatch { id: clip }
    Timer { id: unCopy; interval: Theme.durationSlow * 4; onTriggered: root.copied = false }

    Column {
        id: col
        x: Theme.space3
        y: Theme.space3
        width: parent.width - Theme.space3 * 2
        spacing: Theme.space1

        Text {
            width: parent.width
            text: qsTr("这台电脑开着代理软件的虚拟网卡（%1）").arg(root.adapter)
            wrapMode: Text.Wrap
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
            font.weight: Theme.weightSemibold
            Accessible.role: Accessible.Heading
        }
        Text {
            width: parent.width
            text: qsTr("虚拟网卡（TUN）模式会把远程连接也送进代理，连接会绕路变慢，甚至连不上。"
                + "在代理软件里把组网地址和 Meridian Desk 设成直连就好：Clash Verge 里点「订阅」→ 右键「全局扩展覆写配置」，"
                + "粘贴下面复制的设置，保存后重开虚拟网卡。别的代理软件把 100.64.0.0/10 和 meridiandesk-svc.exe 设成直连。")
            wrapMode: Text.Wrap
            lineHeight: 1.3
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
        Row {
            spacing: Theme.space2
            topPadding: Theme.space1
            OdButton {
                small: true
                kind: "primary"
                text: root.copied ? qsTr("已复制") : qsTr("复制绕开设置")
                onClicked: {
                    clip.copy(root.bypass)
                    root.copied = true
                    unCopy.restart()
                }
            }
            OdButton {
                small: true
                text: qsTr("已设置好，不再提示")
                onClicked: prefs.settledAdapter = root.adapter
            }
        }
    }
}
