// 串流工具条的那一条（design.md 3b StreamToolbar；R-007、D-13，K-04）：连的是哪台、直连还是中继、剪贴板同步中，
// 按钮：画质、显示器（多块，或能改显示缩放时）、文件传输（R-035，放了文件时带个数）、窗口 / 全屏和最小化（用户 2026-12-11：远程时要能回到本机，
// 不用断开）、断开。
// 只画和发信号，展开面板、自动收起、左右拖动的位置在 StreamToolbar。
import QtQuick
import meridiandesk.theme
import "../base"

Rectangle {
    id: root

    /// 连的是哪台电脑
    property string deviceName
    /// 连接方式：direct / relay
    property string linkKind
    /// 延迟毫秒（直连时显示）
    property int latencyMs
    /// 正在重连（K-09）
    property bool reconnecting
    /// 显示器按钮上的名字；空 = 不显示按钮（只有一块、也不能改显示缩放）
    property string displayName
    /// 串流窗口现在是普通窗口：按钮写“全屏”
    property bool windowed
    /// 文件传输面板里放了几个文件：按钮上带个数
    property int fileCount
    /// 整条露在屏幕上（StreamToolbar 收起时为 false）：看不见时状态圆点不动，免得这个置顶小窗整个会话都在重画
    property bool revealed: true
    /// 显示“文件传输”按钮（公网直连的会话不能传文件，R-036）
    property bool files: true
    /// 点了“画质”
    signal qualityClicked()
    /// 点了显示器按钮
    signal displayClicked()
    /// 点了“文件传输”
    signal filesClicked()
    /// 点了“窗口 / 全屏”
    signal windowClicked()
    /// 点了“最小化”
    signal minimizeClicked()
    /// 点了“断开”
    signal disconnectClicked()
    /// 按住条的空白处左右拖了 dx 像素（用户 2026-12-12：工具条挡着对方窗口的标题栏、按钮时能挪开）
    signal dragged(real dx)

    implicitWidth: row.implicitWidth + Theme.space3 * 2
    width: implicitWidth
    height: Theme.sizeControlHeight + Theme.space2 * 2
    radius: Theme.radiusWindow
    color: Theme.streamBar
    border.width: 1
    border.color: Theme.streamButton

    MouseArea {  // 垫在按钮下面：只有空白处和文字能拖，按钮照常点
        anchors.fill: parent
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.OpenHandCursor
        /// 上一次的屏幕横坐标
        property real lastX
        // 用屏幕坐标算：拖动时整个小窗跟着动，条里的坐标会跟着变
        onPressed: m => lastX = mapToGlobal(m.x, 0).x
        onPositionChanged: m => {
            const gx = mapToGlobal(m.x, 0).x
            root.dragged(gx - lastX)
            lastX = gx
        }
    }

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
            still: !root.revealed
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
            onClicked: root.qualityClicked()
        }
        OdButton {
            visible: root.displayName !== ""
            kind: "hud"
            small: true
            text: root.displayName
            onClicked: root.displayClicked()
        }
        OdButton {
            kind: "hud"
            small: true
            visible: root.files
            text: root.fileCount > 0 ? qsTr("文件传输 %1").arg(root.fileCount) : qsTr("文件传输")
            Accessible.description: qsTr("放文件给对方下载：拖进来或按 Ctrl/Command+V")
            onClicked: root.filesClicked()
        }
        OdButton {
            kind: "hud"
            small: true
            text: root.windowed ? qsTr("全屏") : qsTr("窗口")
            Accessible.description: root.windowed ? qsTr("串流画面铺满屏幕") : qsTr("串流画面缩成窗口，能同时用本机")
            onClicked: root.windowClicked()
        }
        OdButton {
            kind: "hud"
            small: true
            text: qsTr("最小化")
            Accessible.description: qsTr("收起串流画面回到本机桌面，连接不断")
            onClicked: root.minimizeClicked()
        }
        OdButton {
            text: qsTr("断开")
            kind: "stop"
            small: true
            onClicked: root.disconnectClicked()
        }
    }
}
