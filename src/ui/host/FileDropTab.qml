// 被控端发送浮窗收起后的小方块（用户 2026-12-11：“这个无法收起来”）：贴在屏幕右边，发送图标，
// 对方放上来文件时右上角红底写个数。点它展开；收起时也能往它上面拖文件（和展开的卡片一样交给 FileSender）。
// 按住上下拖可以挪位置（用户 2026-12-12：“这个图标做小点，以及支持上下移动”）：只上下、不离开右边，免得挡住
// 右边中间的东西又拖丢；移动超过一点点才算拖，松开时不算点击。
import QtQuick
import meridiandesk.theme

Rectangle {
    id: root

    /// 有文件拖到上面或正在闪：换成蓝底蓝边（同展开的卡片）
    property bool hovering
    /// 对方放上来的文件个数，0 不显示角标
    property int offers
    /// 发送开关开着才接拖进来的文件（开关关着时只为对方的文件出现）
    property bool accepting
    /// 正有文件拖在上面（浮窗据此一起变蓝）
    readonly property bool containsDrag: drop.containsDrag

    /// 点了小方块：展开成卡片
    signal expandRequested()
    /// 拖进来的文件，交给 FileSender 发
    signal dropped(var urls)
    /// 按住往上（负）或往下（正）拖了 dy 像素：浮窗跟着挪
    signal moveBy(real dy)

    width: Theme.sizeIconBox  // 只比发送图标大一圈（原来 54，用户嫌大）
    height: width
    radius: Theme.radiusGroup
    color: hovering ? Theme.tintBlue : Theme.card
    border.width: hovering ? Theme.space1 / 2 : 1
    border.color: hovering ? Theme.accent : Theme.hairline
    Behavior on color { ColorAnimation { duration: Theme.durationFast } }
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("展开发送文件")
    Accessible.onPressAction: root.expandRequested()

    SendTile {
        anchors.centerIn: parent
    }
    Rectangle {  // 对方放上来的文件个数
        visible: root.offers > 0
        x: parent.width - width - Theme.space1
        y: Theme.space1
        width: Math.max(height, badge.implicitWidth + Theme.space2)
        height: badge.implicitHeight + Theme.space1
        radius: height / 2
        color: Theme.red
        Text {
            id: badge
            anchors.centerIn: parent
            text: root.offers
            color: Theme.textOnAccent
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
            font.weight: Theme.weightSemibold
        }
    }
    MouseArea {
        /// 上一次的屏幕纵坐标：浮窗自己在动，窗口里的坐标不可靠
        property real lastY
        /// 这次按下后已经拖过：松开不算点击
        property bool dragging
        anchors.fill: parent
        cursorShape: dragging ? Qt.SizeVerCursor : Qt.PointingHandCursor
        onPressed: mouse => {
            lastY = mapToGlobal(mouse.x, mouse.y).y
            dragging = false
        }
        onPositionChanged: mouse => {
            const y = mapToGlobal(mouse.x, mouse.y).y
            if (!dragging && Math.abs(y - lastY) < Theme.space1)
                return
            dragging = true
            root.moveBy(y - lastY)
            lastY = y
        }
        onClicked: if (!dragging) root.expandRequested()
    }
    DropArea {
        id: drop
        enabled: root.accepting
        anchors.fill: parent
        onDropped: d => {
            root.dropped(d.urls)
            d.acceptProposedAction()
        }
    }
}
