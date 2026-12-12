// 被控端发送浮窗右上角的「收起」（用户 2026-12-11：“这个无法收起来”）：朝右的箭头，意思是收到屏幕右边去。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Rectangle {
    id: root

    /// 点了「收起」
    signal clicked()

    width: Theme.space4 + Theme.space2
    height: width
    radius: width / 2
    color: pointer.containsMouse ? Theme.hairline : "transparent"
    Accessible.role: Accessible.Button
    Accessible.name: qsTr("收起")
    Accessible.onPressAction: root.clicked()

    OdIcon {
        x: (parent.width - 7) / 2  // 箭头路径占 x 1～6（icons.js），挪到正中
        y: (parent.height - Theme.sizeChevron) / 2
        width: Theme.sizeChevron
        height: width
        viewSize: Theme.sizeChevron
        path: Icons.chevron
        color: pointer.containsMouse ? Theme.accent : Theme.text2
        strokeWidth: 1.6
    }
    MouseArea {
        id: pointer
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
