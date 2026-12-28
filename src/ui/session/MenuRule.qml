// 控制中心菜单里的分隔线（R-046）：一暗一亮两条，像刻进玻璃的缝。
import QtQuick
import meridiandesk.theme

Item {
    width: parent ? parent.width : 0
    height: Theme.space2 + 1
    Rectangle { x: Theme.space2; y: Theme.space1; width: parent.width - x * 2; height: 1; color: Theme.glassGrooveTop }
    Rectangle { x: Theme.space2; y: Theme.space1 + 1; width: parent.width - x * 2; height: 1; color: Theme.streamButton }
}
