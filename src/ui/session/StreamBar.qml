// 全屏工具条的那一条（design.md 3b StreamToolbar；R-007、R-046）：连的是哪台、直连还是中继，按钮：控制中心、最小化、
// 退出全屏、断开。只画和发信号，自动收起、左右拖动的位置在 StreamToolbar；画质、显示器、文件传输都在控制中心里。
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
    /// 整条露在屏幕上（StreamToolbar 收起时为 false）：看不见时状态圆点不动，免得这个置顶小窗整个会话都在重画
    property bool revealed: true
    /// 点了“控制中心”；right 是按钮右边在条里的横坐标
    signal menuClicked(real right)
    /// 点了“退出全屏”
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
        OdButton {
            id: menuButton
            kind: "hud"
            small: true
            text: qsTr("控制中心")
            onClicked: root.menuClicked(row.x + menuButton.x + menuButton.width)
        }
        OdButton {
            kind: "hud"
            small: true
            text: qsTr("最小化")
            Accessible.description: qsTr("收起串流画面回到本机桌面，连接不断")
            onClicked: root.minimizeClicked()
        }
        OdButton {
            kind: "hud"
            small: true
            text: qsTr("退出全屏")
            Accessible.description: qsTr("串流画面缩成窗口，能同时用本机")
            onClicked: root.windowClicked()
        }
        OdButton {
            text: qsTr("断开")
            kind: "stop"
            small: true
            onClicked: root.disconnectClicked()
        }
    }
}
