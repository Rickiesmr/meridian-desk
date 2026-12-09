// 设备检查器（design.md 3b DeviceInspector；R-004、R-008、R-011、R-017，K-02）：点开列表里的一台电脑，右侧显示
// 名字和系统、状态、连接路径、状态说明（离线多久、FileVault、要升级），中继时列出处理步骤，下面是“连接”和“重新检测”。
// 本人的电脑另有“远程重启服务”（R-009，K-07）和“用兜底远程桌面连接”（R-010，K-08）。渲染图、延迟曲线随 K-09 补。
// 数据都来自 DevicesModel.device()，这里不拼文字。
import QtQuick
import onedesk.theme
import "../base"

Rectangle {
    id: root

    /// DevicesModel.device() 给的一台设备；空表时不显示内容
    property var device: ({})
    /// 对这台正在进行的操作：recheck / restart / fallback（那个按钮转圈），没有时为空
    property string acting
    /// 正在连这台
    property bool connecting: false
    /// 按钮下面的一句提示（重新检测、远程重启、兜底远程桌面的结果），没有时为空
    property string note
    /// note 是不是出错（红字）；否则是普通说明（“已重启”）
    property bool noteError: true
    /// 点了“连接”
    signal connectRequested()
    /// 点了“重新检测”
    signal recheckRequested()
    /// 点了“远程重启服务”（R-009）
    signal restartRequested()
    /// 点了“用兜底远程桌面连接”（R-010）
    signal fallbackRequested()

    readonly property bool has: device && device.id !== undefined

    color: Theme.inspector
    radius: Theme.radiusGroup
    Accessible.role: Accessible.Pane
    Accessible.name: has ? device.name : ""

    Flickable {
        anchors.fill: parent
        anchors.margins: Theme.space5
        contentHeight: column.implicitHeight
        clip: true
        visible: root.has

        Column {
            id: column
            width: parent.width
            spacing: Theme.space4

            Column {
                width: parent.width
                spacing: Theme.space1
                Text {
                    width: parent.width
                    text: root.has ? (root.device.isSelf ? qsTr("%1（本机）").arg(root.device.name) : root.device.name) : ""
                    color: Theme.text1
                    elide: Text.ElideRight
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontTitle2
                    font.weight: Theme.weightSemibold
                }
                Text {
                    width: parent.width
                    text: root.has ? root.device.subtitle : ""
                    color: Theme.text2
                    wrapMode: Text.Wrap
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontFootnote
                }
            }

            OdStatus {
                text: root.has ? root.device.statusText : ""
                kind: root.has ? root.device.statusKind : "neutral"
            }

            ConnectionPath {
                width: parent.width
                visible: root.has && !root.device.isSelf
                kind: root.has ? root.device.linkKind : "none"
                relayName: root.has ? root.device.relayName : ""
                idleText: root.has ? root.device.statusText : ""
            }

            Repeater {
                model: root.has ? root.device.detail : []
                delegate: Text {
                    required property string modelData  // detail 里的一行
                    width: column.width
                    text: modelData
                    color: Theme.text2
                    wrapMode: Text.Wrap
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                }
            }

            // 中继的处理步骤有先后：先查防火墙，再看路由器和 IPv6，最后换网络，所以编号
            OdCallout {
                width: parent.width
                visible: root.has && root.device.relayHelp.length > 0
                tone: Theme.orange
                title: qsTr("为什么走中继、怎么改成直连")
                body: root.has ? root.device.relayHelp.map((s, i) => (i + 1) + ". " + s).join("\n") : ""
            }

            Row {
                spacing: Theme.space2
                visible: root.has && !root.device.isSelf
                OdButton {
                    text: qsTr("连接")
                    kind: "primary"
                    enabled: root.has && root.device.canConnect
                    loading: root.connecting
                    onClicked: root.connectRequested()
                }
                OdButton {
                    text: qsTr("重新检测")
                    enabled: root.has && root.device.online
                    loading: root.acting === "recheck"
                    onClicked: root.recheckRequested()
                }
            }

            // 只有本人的电脑有这两个（R-006 第 6 条）。远程重启只重启那台电脑的推流进程，不重启系统服务和电脑
            // （spec.md R-009 补充说明），推流服务异常时最需要它；推流整个用不了时再用兜底远程桌面（D-04）
            Row {
                visible: root.has && root.device.canRestart
                spacing: Theme.space3
                OdButton {
                    text: qsTr("远程重启服务")
                    kind: root.has && root.device.hostAbnormal ? "primary" : "normal"
                    loading: root.acting === "restart"
                    onClicked: root.restartRequested()
                }
                OdButton {
                    text: qsTr("用兜底远程桌面连接")
                    loading: root.acting === "fallback"
                    onClicked: root.fallbackRequested()
                }
            }

            Text {
                width: parent.width
                visible: root.note.length > 0
                text: root.note
                color: root.noteError ? Theme.red : Theme.text2
                wrapMode: Text.Wrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
            }
        }
    }
}
