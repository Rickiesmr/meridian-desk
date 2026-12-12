// 被控端发送浮窗的蓝底发送图标（R-031）：展开的卡片标题行和收起后的小方块（FileDropTab）共用。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Rectangle {
    width: Theme.sizeIconBox * 3 / 4
    height: width
    radius: Theme.radiusButton
    color: Theme.tileBlue
    OdIcon {
        anchors.centerIn: parent
        path: Icons.download
        color: Theme.textOnAccent
        rotation: 180  // 往外发：下载图标倒过来
    }
}
