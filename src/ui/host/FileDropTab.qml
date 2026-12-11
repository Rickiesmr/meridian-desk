// 被控端发送浮窗收起后的小方块（用户 2026-12-11：“这个无法收起来”）：贴在屏幕右边，发送图标，
// 对方放上来文件时右上角红底写个数。点它展开；收起时也能往它上面拖文件（和展开的卡片一样交给 FileSender）。
import QtQuick
import onedesk.theme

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

    width: Theme.sizeIconBox + Theme.space2 * 2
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
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: root.expandRequested()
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
