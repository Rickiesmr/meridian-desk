// 串流工具条的“切换显示器”菜单（design.md 3b StreamToolbar；R-007，K-04）：那台电脑的每块显示器一个按钮，正在推的那块高亮。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// 那台电脑的显示器：[{ index, name, primary, width, height }]
    property var displays: []
    /// 正在推的显示器编号
    property int currentDisplay
    /// 选了一块
    signal picked(int index)

    spacing: Theme.space2
    Accessible.role: Accessible.PopupMenu
    Accessible.name: qsTr("切换显示器")

    Repeater {
        model: root.displays
        OdButton {
            /// 这一块显示器：{ index, name, primary, width, height }
            required property var modelData
            width: root.width
            kind: modelData.index === root.currentDisplay ? "primary" : "hud"
            text: qsTr("%1　%2×%3").arg(modelData.name).arg(modelData.width).arg(modelData.height)
            onClicked: root.picked(modelData.index)
        }
    }
}
