// 检查器里状态说明和提示块（原型 .note、.callout）：离线多久、FileVault、要升级这些说明行（errors.md「检查器说明」），
// 本机和分享来的电脑各一段说明，中继时点“查看原因”展开的处理步骤（有先后：先查防火墙，再看路由器和 IPv6，最后换网络）。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// DevicesModel.device()
    property var device: ({})
    /// 中继的处理步骤展开着
    property bool whyShown: false

    readonly property bool has: device && device.id !== undefined

    spacing: Theme.space3
    topPadding: Theme.space3

    // 能连时说一句路是怎么走的（原型 note）；直连不写“经 IPv6”：组网服务不报走的是 v4 还是 v6
    Text {
        visible: text.length > 0
        width: root.width
        text: !root.has || root.device.detail.length > 0 ? ""
            : root.device.statusKind === "direct" ? qsTr("点对点直连，不经过任何中转服务器。")
            : root.device.statusKind === "linking" ? qsTr("两边正在找直连的路，这期间先经中继传，通常不到半分钟。现在就可以连接。")
            : root.device.statusKind === "relay" ? qsTr("现在经%1的中继转发，画面可能卡顿。点「查看原因」逐项排查。")
                                                   .arg(root.device.relayName || qsTr("组网"))
            : ""
        color: Theme.text2
        wrapMode: Text.Wrap
        lineHeight: 1.3
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }

    Repeater {
        model: root.has ? root.device.detail : []
        delegate: Text {
            required property string modelData  // detail 里的一行
            width: root.width
            text: modelData
            color: Theme.text2
            wrapMode: Text.Wrap
            lineHeight: 1.3
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
    }

    OdCallout {
        visible: root.has && root.device.isSelf
        body: root.has && root.device.label === "busy"
              ? qsTr("有人正在控制这台电脑。要停下，关掉侧栏的「允许被控」，画面会马上断开。")
              : qsTr("这是你正在用的电脑。别的电脑能不能控制它，由侧栏的「允许被控」决定。")
    }

    OdCallout {
        visible: root.has && root.device.label === "controlling_me"
        body: qsTr("它正在控制这台电脑，所以不能反过来控制它，不然两边的画面会互相套着。先断开现在的连接，再从这里连。")
    }

    OdCallout {
        visible: root.has && root.device.group === "shared"
        body: root.has ? qsTr("%1 分享给你的电脑：你能请求控制，但远程重启软件和兜底远程桌面只有电脑主人能用，也看不到 %1 的其他电脑。")
                         .arg(root.device.ownerName || qsTr("对方")) : ""
    }

    OdCallout {  // 原型 old：红色提示块写清双方版本
        visible: root.has && root.device.label === "version_too_old"
        tone: Theme.red
        title: root.has ? root.device.statusText : ""
        body: root.has ? qsTr("那台电脑是 %1，设备间协议的大版本不同，不能连接。").arg(root.device.appVersion || qsTr("旧版本")) : ""
    }

    OdCallout {
        visible: root.whyShown && root.has && root.device.relayHelp.length > 0
        tone: Theme.orange
        title: qsTr("为什么走中继、怎么改成直连")
        body: root.has ? root.device.relayHelp.map((s, i) => (i + 1) + ". " + s).join("\n") : ""
    }
}
