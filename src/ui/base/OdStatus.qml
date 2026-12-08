// 设计系统基础组件：状态胶囊（圆点 + 文字）。颜色只表示状态，并且一定和文字一起出现（不只靠颜色区分）。
import QtQuick
import onedesk.theme

Rectangle {
    id: root

    /// 显示的文字（errors.md「状态标签」的界面文字）
    property string text
    /// 颜色类别：direct 绿、relay 橙、busy 蓝、error 红、neutral 灰
    property string kind: "neutral"

    readonly property color tone: kind === "direct" ? Theme.green
                                : kind === "relay" ? Theme.orange
                                : kind === "busy" ? Theme.accent
                                : kind === "error" ? Theme.red
                                : Theme.text3

    visible: text.length > 0
    implicitHeight: label.implicitHeight + Theme.space1 * 2
    implicitWidth: dot.width + label.implicitWidth + Theme.space2 * 3
    radius: Theme.radiusPill
    color: Theme.statusBg

    Rectangle {
        id: dot
        width: Theme.space2
        height: Theme.space2
        radius: Theme.radiusPill
        color: root.tone
        anchors.left: parent.left
        anchors.leftMargin: Theme.space2
        anchors.verticalCenter: parent.verticalCenter
    }

    Text {
        id: label
        text: root.text
        color: root.tone
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        font.weight: Theme.weightMedium
        anchors.left: dot.right
        anchors.leftMargin: Theme.space2
        anchors.verticalCenter: parent.verticalCenter
    }
}
