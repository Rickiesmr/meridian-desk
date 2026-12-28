// 控制中心菜单里的一行（R-046）：立体图标块、名字，有下一级时右边一个箭头。放在深色玻璃上；指着、展开时这一行浮起来一层。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

OdSurface {
    id: root

    /// 图标块（src/ui/art/icon-名字.png）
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

    /// 鼠标指着
    readonly property bool hovered: area.containsMouse
    readonly property bool lit: area.containsMouse || activeFocus || open

    width: parent ? parent.width : 0
    height: Theme.space10
    radius: Theme.radiusButton
    lift: 0
    topColor: !lit ? "transparent" : stop ? Theme.stopTop : Theme.glassKeyTop
    bottomColor: !lit ? "transparent" : stop ? Theme.stopBottom : Theme.glassKeyBottom
    edgeColor: !lit ? "transparent" : stop ? Theme.stopEdge : Theme.streamButton
    sheenColor: lit ? Theme.glassSheen : "transparent"
    activeFocusOnTab: true
    Accessible.role: Accessible.MenuItem
    Accessible.name: note ? text + "，" + note : text
    Accessible.onPressAction: root.clicked()
    Keys.onReturnPressed: root.clicked()
    Keys.onSpacePressed: root.clicked()
    Keys.onDownPressed: nextItemInFocusChain(true).forceActiveFocus()
    Keys.onUpPressed: nextItemInFocusChain(false).forceActiveFocus()

    OdArt {
        id: glyph
        name: "icon-" + root.icon
        x: Theme.space1 + Theme.space1 / 2
        anchors.verticalCenter: parent.verticalCenter
        width: Theme.sizeTileIcon
        height: width
        scale: area.pressed ? 0.92 : 1
    }
    Text {
        id: name
        anchors.left: glyph.right
        anchors.leftMargin: Theme.space2
        anchors.right: tail.left
        anchors.verticalCenter: parent.verticalCenter
        text: root.text
        elide: Text.ElideRight
        color: root.stop && !root.lit ? Theme.streamRed : Theme.streamText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBody
        font.weight: Theme.weightMedium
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
            rotation: root.open ? 180 : 0  // 下一级在左边展开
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
