// 标签条里的一个标签（specs/006 R-602）：状态圆点、电脑名、关闭。当前这个浮起来一层，别的是平的；太窄时只剩圆点，名字给读屏。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

OdSurface {
    id: root

    /// 电脑名
    property string text
    /// 连接方式：direct / relay / linking
    property string linkKind
    /// 正在重连
    property bool reconnecting
    /// 就是现在看着的这台
    property bool current
    /// 只剩圆点
    property bool compact
    /// 放在深色玻璃上（全屏工具条、等待页）；不是就放在白色标题栏上
    property bool onGlass
    /// 点了它
    signal clicked()
    /// 点了关闭（中键点一下也算，和浏览器一样）
    signal closeClicked()

    readonly property bool hot: area.containsMouse || closeArea.containsMouse
    readonly property bool closable: !compact && (current || hot)

    radius: Theme.radiusControl - 2
    glass: onGlass
    lift: current && !onGlass ? 2 : 0
    topColor: current ? (onGlass ? Theme.streamSpinTrack : Theme.streamTitle) : hot ? (onGlass ? Theme.glassKeyBottom : Theme.streamGrooveTop) : "transparent"
    bottomColor: topColor
    edgeColor: current ? (onGlass ? Theme.streamButton : Theme.streamGrooveTop) : "transparent"
    sheenColor: "transparent"
    Accessible.role: Accessible.PageTab
    Accessible.name: reconnecting ? qsTr("%1，正在重连").arg(text) : text
    Accessible.selected: current
    Accessible.onPressAction: root.clicked()

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.MiddleButton
        onClicked: m => m.button === Qt.MiddleButton ? root.closeClicked() : root.clicked()
    }

    Rectangle {
        id: dot
        width: Theme.sizeStatusDot
        height: width
        radius: width / 2
        anchors.verticalCenter: parent.verticalCenter
        x: root.compact ? (parent.width - width) / 2 : Theme.space2
        color: root.reconnecting || root.linkKind === "relay" ? (root.onGlass ? Theme.streamOrange : Theme.streamTitleOrange)
             : root.linkKind === "direct" ? (root.onGlass ? Theme.streamGreen : Theme.streamTitleGreen)
             : root.onGlass ? Theme.streamText : Theme.streamTitleText
    }

    Text {
        visible: !root.compact
        anchors.verticalCenter: parent.verticalCenter
        x: dot.x + dot.width + Theme.space1 + 2
        width: parent.width - x - (root.closable ? closeButton.width + Theme.space1 : Theme.space2)
        text: root.text
        elide: Text.ElideRight
        color: root.onGlass ? Theme.streamText : Theme.streamTitleText
        opacity: root.current ? 1 : 0.72
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        font.weight: root.current ? Theme.weightSemibold : Theme.weightRegular
    }

    Rectangle {
        id: closeButton
        visible: root.closable
        width: Theme.space4
        height: width
        radius: width / 2
        anchors.right: parent.right
        anchors.rightMargin: Theme.space1
        anchors.verticalCenter: parent.verticalCenter
        color: closeArea.containsMouse ? (root.onGlass ? Theme.streamButton : Theme.streamGrooveTop) : "transparent"
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("关闭 %1").arg(root.text)
        Accessible.onPressAction: root.closeClicked()
        OdIcon {
            anchors.centerIn: parent
            width: Theme.sizeChevron
            height: width
            path: Icons.close
            color: root.onGlass ? Theme.streamText : Theme.streamTitleText
        }
        MouseArea {
            id: closeArea
            anchors.fill: parent
            hoverEnabled: true
            onClicked: root.closeClicked()
        }
    }
}
