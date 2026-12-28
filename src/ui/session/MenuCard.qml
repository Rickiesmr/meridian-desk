// 控制中心里的一张深色玻璃卡片（R-046）：主菜单一张，展开的画质、显示器一张。
import QtQuick
import meridiandesk.theme
import "../base"

OdSurface {
    glass: true
    lift: 3
    radius: Theme.radiusWindow
    MouseArea { anchors.fill: parent }  // 点在卡片空白处不算点菜单外面
}
