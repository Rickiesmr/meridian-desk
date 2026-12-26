// 控制中心菜单里的一行（R-046）：图标、名字，有下一级时右边一个箭头。放在深色玻璃上。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Rectangle {
    id: root

    /// icons.js 里的图标
    property string icon
    /// 名字
    property string text
    /// 右边的灰字（现在是哪块屏幕、几个在传）
    property string note
    /// 有下一级，右边画箭头
    property bool more
    /// 它的下一级开着
    property bool open
    /// 红字：断开
    property bool stop
    /// 点了，或按了回车、空格
    signal clicked()

    readonly property bool lit: area.containsMouse || activeFocus || open

    width: parent ? parent.width : 0
    height: Theme.sizeButtonHeight
    radius: Theme.radiusControl
    color: lit ? (stop ? Theme.streamStop : Theme.streamButton) : "transparent"
    activeFocusOnTab: true
    Accessible.role: Accessible.MenuItem
    Accessible.name: note ? text + "，" + note : text
    Accessible.onPressAction: root.clicked()
    Keys.onReturnPressed: root.clicked()
    Keys.onSpacePressed: root.clicked()
    Keys.onDownPressed: nextItemInFocusChain(true).forceActiveFocus()
    Keys.onUpPressed: nextItemInFocusChain(false).forceActiveFocus()

    OdIcon {
        id: glyph
        path: root.icon
        color: name.color
        x: Theme.space3
        anchors.verticalCenter: parent.verticalCenter
        width: Theme.sizeNavIcon
        height: width
    }
    Text {
        id: name
        anchors.left: glyph.right
        anchors.leftMargin: Theme.space3
        anchors.right: tail.left
        anchors.verticalCenter: parent.verticalCenter
        text: root.text
        elide: Text.ElideRight
        color: root.stop && !root.lit ? Theme.streamRed : Theme.streamText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBody
    }
    Row {
        id: tail
        anchors.right: parent.right
        anchors.rightMargin: Theme.space3
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.space2
        Text {
            anchors.verticalCenter: parent.verticalCenter
            visible: root.note !== ""
            text: root.note
            color: Theme.streamText
            opacity: 0.65
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
        OdIcon {
            anchors.verticalCenter: parent.verticalCenter
            visible: root.more
            path: Icons.chevron
            viewSize: Theme.sizeChevron
            width: Theme.sizeChevron * 0.75
            height: width
            strokeWidth: 1.6
            color: Theme.streamText
            opacity: 0.65
        }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
