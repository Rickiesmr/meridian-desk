// 串流时短暂显示的一句话（R-007、R-044）：切到了哪块显示器、缩放改成了多少、剪贴板只同步了前 1 MB。
// 自己一个小窗，浮在串流画面顶上正中、标题栏下面；不接焦点、不挡远程操作太久，几秒后自己消失。
import QtQuick
import QtQuick.Window
import meridiandesk.theme
import "../base"

Window {
    id: root

    /// 串流窗口在屏幕上的位置（StreamWindow.frame）；宽为 0 时放屏幕顶上
    property rect frame
    /// 串流窗口标题栏的高度，全屏时为 0
    property int barHeight

    /// 显示一句话，几秒后自己消失；上一句还在就直接换掉。long：不是用户刚做的动作引出来的，多留一会儿
    function show(text, long = false) {
        label.text = text
        timer.interval = Theme.durationSlow * (long ? 12 : 4)
        visible = true
        timer.restart()
    }

    transientParent: null
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus | Qt.WindowTransparentForInput
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：主界面不在前台时工具窗口默认会藏起来
    title: qsTr("提示")
    color: "transparent"
    width: label.implicitWidth + Theme.space4 * 2
    height: label.implicitHeight + Theme.space2 * 2
    x: frame.width > 0 ? frame.x + (frame.width - width) / 2 : Screen.virtualX + (Screen.width - width) / 2
    y: (frame.width > 0 ? frame.y : Screen.virtualY) + barHeight + Theme.space10

    OdSurface {
        anchors.fill: parent
        radius: height / 2
        glass: true
        Text {
            id: label
            anchors.centerIn: parent
            color: Theme.streamText
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
            Accessible.role: Accessible.AlertMessage
            Accessible.name: text
        }
    }

    Timer {
        id: timer
        onTriggered: root.visible = false
    }
}
