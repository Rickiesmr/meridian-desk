// 设计系统基础组件：搜索框（设备列表“搜索电脑”）。放大镜 + 输入，Esc 清空；输入框样式照 styleguide.html（高 28、圆角 8）。
import QtQuick
import meridiandesk.theme

Rectangle {
    id: root

    /// 框里的字
    property alias text: input.text
    /// 没输入时的提示
    property string placeholder
    /// 字变了
    signal edited(string text)

    implicitHeight: Theme.sizeControlHeight
    implicitWidth: Theme.sizeSidebar
    radius: Theme.radiusControl
    color: Theme.field
    border.width: input.activeFocus ? Theme.space1 / 2 : 0
    border.color: Theme.focus

    // 放大镜：圆加一道斜线，跟着文字颜色走
    Canvas {
        id: glass
        width: Theme.space3
        height: Theme.space3
        anchors.left: parent.left
        anchors.leftMargin: Theme.space2
        anchors.verticalCenter: parent.verticalCenter
        onPaint: {
            const c = getContext("2d")
            c.reset()
            c.strokeStyle = Theme.text3
            c.lineWidth = 1.5
            c.beginPath()
            c.arc(width * 0.42, height * 0.42, width * 0.32, 0, Math.PI * 2)
            c.moveTo(width * 0.66, height * 0.66)
            c.lineTo(width * 0.95, height * 0.95)
            c.stroke()
        }
    }

    TextInput {
        id: input
        anchors.left: glass.right
        anchors.leftMargin: Theme.space1 + Theme.space1 / 2
        anchors.right: parent.right
        anchors.rightMargin: Theme.space2
        anchors.verticalCenter: parent.verticalCenter
        clip: true
        color: Theme.text1
        selectionColor: Theme.selection
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        activeFocusOnTab: true
        Accessible.role: Accessible.EditableText
        Accessible.name: root.placeholder
        Keys.onEscapePressed: text = ""
        onTextChanged: root.edited(text)

        Text {
            anchors.fill: parent
            visible: !input.text && !input.activeFocus
            text: root.placeholder
            color: Theme.text3
            font: input.font
            verticalAlignment: Text.AlignVCenter
        }
    }
}
