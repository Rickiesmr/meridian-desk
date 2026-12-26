// 控制中心里的一张深色玻璃卡片（R-046）：主菜单一张，展开的画质、显示器一张。
import QtQuick
import meridiandesk.theme

Rectangle {
    radius: Theme.radiusWindow
    color: Theme.streamMenu
    border.width: 1
    border.color: Theme.streamButton
    MouseArea { anchors.fill: parent }  // 点在卡片空白处不算点菜单外面
}
