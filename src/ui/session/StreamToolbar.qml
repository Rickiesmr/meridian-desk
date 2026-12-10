// 串流工具条（design.md 3b StreamToolbar；R-007、D-13，K-04；样子照原型 prototype/index.html 的串流窗口顶栏）。
// 控制别的电脑时浮在屏幕顶部中间：连的是哪台、直连还是中继、剪贴板同步中；能调画质（只影响这次连接）、切显示器、断开。
// 做成单独的置顶小窗，不画进 moonlight 的 SDL 串流窗口：SDL 窗口里没有 Qt 控件和读屏支持。面板在小窗里往下展开。
import QtQuick
import QtQuick.Window
import onedesk.theme
import "../base"

Window {
    id: root

    /// 连的是哪台电脑
    property string deviceName
    /// 连接方式：direct / relay
    property string linkKind
    /// 延迟毫秒（直连时显示）
    property int latencyMs
    /// 正在重连（K-09）：状态写“正在重连”
    property bool reconnecting
    /// 那台电脑的显示器：[{ index, name, primary, width, height }]；只有一块时不显示菜单
    property var displays: []
    /// 正在推的显示器编号
    property int currentDisplay
    /// 这次连接的画质：{ width, height, fps, bitrateKbps }
    property var quality: ({})
    /// 点了“按新画质重新连接”
    signal qualityRequested(int width, int height, int fps, int bitrateKbps)
    /// 在显示器菜单里选了另一块
    signal displaySwitchRequested(int index)
    /// 点了“断开”
    signal disconnectRequested()

    /// 在工具条下方短暂显示一句话（切到了哪块、剪贴板只同步了前 1 MB）
    function showNotice(text) {
        notice.text = text
        noticeTimer.restart()
    }

    /// 展开着的面板：""、"quality"、"display"
    property string panel: ""
    readonly property var current: displays.find(d => d.index === currentDisplay) || ({})

    title: qsTr("%1 的串流工具条").arg(deviceName)
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    color: "transparent"
    width: Math.max(bar.implicitWidth, panel ? box.implicitWidth : 0)
    height: column.implicitHeight
    x: Screen.virtualX + (Screen.width - width) / 2
    y: Screen.virtualY + Theme.space2
    onVisibleChanged: panel = ""

    Column {
        id: column
        width: parent.width
        spacing: Theme.space2

        Rectangle {
            id: bar
            anchors.horizontalCenter: parent.horizontalCenter
            implicitWidth: row.implicitWidth + Theme.space3 * 2
            width: implicitWidth
            height: Theme.sizeControlHeight + Theme.space2 * 2
            radius: Theme.radiusWindow
            color: Theme.streamBar
            border.width: 1
            border.color: Theme.streamButton

            Row {
                id: row
                anchors.centerIn: parent
                spacing: Theme.space3

                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.deviceName
                    color: Theme.streamText
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                    font.weight: Theme.weightSemibold
                }
                OdStatus {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: root.reconnecting || root.linkKind === "direct" || root.linkKind === "relay"
                    onGlass: true
                    kind: root.reconnecting ? "warn" : root.linkKind
                    text: root.reconnecting ? qsTr("正在重连") : root.linkKind === "relay" ? qsTr("中继")
                          : root.latencyMs > 0 ? qsTr("直连 %1 毫秒").arg(root.latencyMs) : qsTr("直连")
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("剪贴板同步中")
                    color: Theme.streamText
                    opacity: 0.75
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontFootnote
                }
                OdButton {
                    kind: "hud"
                    small: true
                    text: qsTr("画质")
                    onClicked: root.panel = root.panel === "quality" ? "" : "quality"
                }
                OdButton {
                    visible: root.displays.length > 1
                    kind: "hud"
                    small: true
                    text: root.current.name || qsTr("显示器")
                    onClicked: root.panel = root.panel === "display" ? "" : "display"
                }
                OdButton {
                    text: qsTr("断开")
                    kind: "stop"
                    small: true
                    onClicked: root.disconnectRequested()
                }
            }
        }

        Rectangle {
            id: box
            visible: root.panel !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            implicitWidth: Theme.sizeInspector
            width: implicitWidth
            height: (root.panel === "quality" ? quality.implicitHeight : displayMenu.implicitHeight) + Theme.space4 * 2
            radius: Theme.radiusWindow
            color: Theme.streamBar
            border.width: 1
            border.color: Theme.streamButton
            Keys.onEscapePressed: root.panel = ""

            QualityPanel {
                id: quality
                visible: root.panel === "quality"
                anchors.fill: parent
                anchors.margins: Theme.space4
                quality: root.quality
                nativeRes: {
                    const d = root.displays.find(x => x.index === root.currentDisplay)
                    return d && d.width > 0 ? d.width + "x" + d.height : ""
                }
                onApplied: (w, h, fps, kbps) => {
                    root.panel = ""
                    root.qualityRequested(w, h, fps, kbps)
                }
            }

            Column {
                id: displayMenu
                visible: root.panel === "display"
                anchors.fill: parent
                anchors.margins: Theme.space4
                spacing: Theme.space2
                Accessible.role: Accessible.PopupMenu
                Accessible.name: qsTr("切换显示器")

                Repeater {
                    model: root.displays
                    OdButton {
                        /// 这一块显示器：{ index, name, primary, width, height }
                        required property var modelData
                        width: displayMenu.width
                        kind: modelData.index === root.currentDisplay ? "primary" : "hud"
                        text: qsTr("%1　%2×%3").arg(modelData.name).arg(modelData.width).arg(modelData.height)
                        onClicked: {
                            root.panel = ""
                            root.displaySwitchRequested(modelData.index)
                        }
                    }
                }
            }
        }

        Rectangle {
            visible: notice.text !== "" && noticeTimer.running
            anchors.horizontalCenter: parent.horizontalCenter
            width: notice.implicitWidth + Theme.space4 * 2
            height: notice.implicitHeight + Theme.space2 * 2
            radius: Theme.radiusPill
            color: Theme.streamBar
            border.width: 1
            border.color: Theme.streamButton

            Text {
                id: notice
                anchors.centerIn: parent
                color: Theme.streamText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }

    Timer {
        id: noticeTimer
        interval: Theme.durationSlow * 4
    }
}
