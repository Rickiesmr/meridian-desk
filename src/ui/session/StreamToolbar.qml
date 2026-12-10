// 串流工具条（design.md 3b StreamToolbar；R-007、D-13，K-04；原型串流窗口顶栏）：浮在屏幕顶部中间的置顶小窗（SDL 串流窗口里
// 没有 Qt 控件和读屏），条本身在 StreamBar，面板在小窗里往下展开。用户 2026-12-11：平时收到顶上只露一颗把手，鼠标移上去
// 整条滑下来、移开一会儿收回（开流后先露 3 秒；有面板、重连、提示时不收）；面板展开后点到别处（小窗失去激活）就收回。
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
    /// 正在重连（K-09）：状态写“正在重连”，工具条不收
    property bool reconnecting
    /// 那台电脑的显示器：[{ index, name, primary, width, height }]；只有一块时不显示菜单
    property var displays: []
    /// 正在推的显示器编号
    property int currentDisplay
    /// 这次连接的画质：{ width, height, fps, bitrateKbps }
    property var quality: ({})
    /// 串流窗口现在是普通窗口（SessionModel.windowed）
    property bool windowed
    /// 点了“按新画质重新连接”
    signal qualityRequested(int width, int height, int fps, int bitrateKbps)
    /// 在显示器菜单里选了另一块
    signal displaySwitchRequested(int index)
    /// 点了“窗口 / 全屏”
    signal windowToggleRequested()
    /// 点了“最小化”
    signal minimizeRequested()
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
    /// 整条该露出来
    readonly property bool shown: panel !== "" || reconnecting || noticeTimer.running || hover.hovered || linger.running || peek.running
    /// 露出的程度：0 只剩把手，1 整条在屏幕上；动画里小窗保持大尺寸，收完才缩成把手大小
    property real reveal: shown ? 1 : 0
    Behavior on reveal {
        enabled: !reducedMotion
        NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
    }

    title: qsTr("%1 的串流工具条").arg(deviceName)
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    transientParent: null  // 不挂在主窗口下：挂着时主窗口激活也算它激活（QWindow::isActive），点回主窗口面板收不回
    color: "transparent"
    width: reveal > 0 ? Math.max(bar.width, panel ? box.implicitWidth : 0) : Theme.sizeSidebar
    height: reveal > 0 ? column.implicitHeight + Theme.space2 : Theme.space3
    x: Screen.virtualX + (Screen.width - width) / 2
    y: Screen.virtualY
    onVisibleChanged: { panel = ""; if (visible) peek.restart() }
    // 面板一打开就拿激活（读屏、键盘打开时窗口本来没激活），点到串流画面或别的窗口时 active 变 false，面板收回
    onPanelChanged: if (panel !== "") requestActivate()
    onActiveChanged: if (!active) panel = ""

    HoverHandler {
        id: hover
        onHoveredChanged: if (!hovered) linger.restart()
    }

    Rectangle {  // 把手：收起时屏幕顶上的一小颗深色胶囊（浅色、深色的远程桌面上都看得见），告诉人工具条在这里
        anchors.horizontalCenter: parent.horizontalCenter
        y: Theme.space1 / 2
        width: Theme.sizeNavIcon * 4
        height: Theme.space2 + 2
        radius: height / 2
        color: Theme.streamBar
        border.width: 1
        border.color: Theme.streamButton
        opacity: 1 - root.reveal
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("显示串流工具条")
        Rectangle {
            anchors.centerIn: parent
            width: parent.width / 2
            height: Theme.space1 / 2
            radius: height / 2
            color: Theme.streamSpinTrack
        }
    }

    Column {
        id: column
        width: parent.width
        y: Theme.space2 - (1 - root.reveal) * (bar.height + Theme.space3)
        opacity: root.reveal
        spacing: Theme.space2

        StreamBar {
            id: bar
            anchors.horizontalCenter: parent.horizontalCenter
            deviceName: root.deviceName
            linkKind: root.linkKind
            latencyMs: root.latencyMs
            reconnecting: root.reconnecting
            displayName: root.displays.length > 1 ? (root.current.name || qsTr("显示器")) : ""
            windowed: root.windowed
            onQualityClicked: root.panel = root.panel === "quality" ? "" : "quality"
            onDisplayClicked: root.panel = root.panel === "display" ? "" : "display"
            onWindowClicked: root.windowToggleRequested()
            onMinimizeClicked: {
                root.panel = ""
                root.minimizeRequested()
            }
            onDisconnectClicked: root.disconnectRequested()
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

            DisplayMenu {
                id: displayMenu
                visible: root.panel === "display"
                anchors.fill: parent
                anchors.margins: Theme.space4
                displays: root.displays
                currentDisplay: root.currentDisplay
                onPicked: index => {
                    root.panel = ""
                    root.displaySwitchRequested(index)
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
    Timer {  // 鼠标移开后再留一会儿，免得擦边就收
        id: linger
        interval: Theme.durationSlow
    }
    Timer {  // 开流后先露 3 秒
        id: peek
        interval: Theme.durationSlow * 4
    }
}
