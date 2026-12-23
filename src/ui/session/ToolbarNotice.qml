// 串流工具条下方短暂显示的一句话（design.md 3b StreamToolbar；R-007、R-044）：切到了哪块显示器、缩放改成了多少、剪贴板只同步了
// 前 1 MB。从 StreamToolbar 拆出来：那边加了「显示缩放」后超过 200 行。
import QtQuick
import meridiandesk.theme

Rectangle {
    id: root

    /// 正在显示一句话：这时工具条不收
    readonly property bool showing: timer.running

    /// 显示一句话，几秒后自己消失；上一句还在就直接换掉
    function show(text) {
        label.text = text
        timer.restart()
    }

    visible: showing && label.text !== ""
    width: label.implicitWidth + Theme.space4 * 2
    height: label.implicitHeight + Theme.space2 * 2
    radius: Theme.radiusPill
    color: Theme.streamBar
    border.width: 1
    border.color: Theme.streamButton

    Text {
        id: label
        anchors.centerIn: parent
        color: Theme.streamText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }

    Timer {
        id: timer
        interval: Theme.durationSlow * 4
    }
}
