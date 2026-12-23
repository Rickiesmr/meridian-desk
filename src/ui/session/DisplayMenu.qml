// 串流工具条的“切换显示器”菜单（design.md 3b StreamToolbar；R-007，K-04）：那台电脑的每块显示器一个按钮，正在推的那块高亮；
// 下面是正在推的那块屏幕的「显示缩放」（ScalePicker，R-044），那块屏幕不能改时不显示。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// 那台电脑的显示器（SessionModel.displays）：[{ index, name, primary, width, height, scaleSteps }]
    property var displays: []
    /// 正在推的显示器编号
    property int currentDisplay
    /// 正在等对方改完显示缩放
    property bool scaleBusy
    /// 选了一块
    signal picked(int index)
    /// 选了一档显示缩放，step 是 scaleSteps 里的那一项
    signal scalePicked(var step)

    /// 正在推的那块；刚被拔掉时找不到
    readonly property var current: displays.find(d => d.index === currentDisplay)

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

    Rectangle {
        visible: scale.visible
        width: parent.width
        height: 1
        color: Theme.streamButton
    }
    ScalePicker {
        id: scale
        visible: steps.length > 1
        width: parent.width
        steps: root.current ? root.current.scaleSteps : []
        busy: root.scaleBusy
        onPicked: step => root.scalePicked(step)
    }
}
