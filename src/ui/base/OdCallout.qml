// 提示块（design.md 3b 基础组件 OdCallout；原型 .callout）：按语义着色的浅色底 + 粗体标题 + 正文，可带一个链接按钮。
// 颜色只表示语义：绿 成功、橙 要用户处理、红 出错、蓝 说明和进行中。
import QtQuick
import meridiandesk.theme

Rectangle {
    id: callout

    /// 竖条颜色：Theme.green / orange / red / accent
    property color tone: Theme.accent
    /// 标题（一句话说清发生了什么）
    property string title
    /// 正文，可空
    property string body
    /// 可选：正文下面的链接按钮文字，空时不显示
    property string linkText
    /// 点了链接按钮
    signal linkActivated()

    width: parent ? parent.width : 0
    height: calloutCol.implicitHeight + Theme.space3 * 2 - Theme.space1
    radius: Theme.radiusButton
    color: Qt.colorEqual(tone, Theme.orange) ? Theme.tintOrange
         : Qt.colorEqual(tone, Theme.red) ? Theme.tintRed
         : Qt.colorEqual(tone, Theme.green) ? Theme.tintGreen : Theme.tintBlue

    Column {
        id: calloutCol
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Theme.space3
        anchors.rightMargin: Theme.space3
        spacing: Theme.space1 / 2

        Text {
            width: parent.width
            text: callout.title
            wrapMode: Text.Wrap
            visible: callout.title !== ""
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
            font.weight: Theme.weightSemibold
        }
        Text {
            width: parent.width
            visible: callout.body !== ""
            text: callout.body
            wrapMode: Text.Wrap
            color: Theme.text1
            lineHeight: 1.3
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
        OdButton {
            small: true
            visible: callout.linkText !== ""
            text: callout.linkText
            onClicked: callout.linkActivated()
        }
    }
}
