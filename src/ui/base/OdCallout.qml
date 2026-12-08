// 提示块（design.md 3b 基础组件 OdCallout；设计系统样张的 callout）：左边一道颜色竖条 + 标题 + 正文，可带一个链接按钮。
// 颜色只表示语义：绿 成功、橙 要用户处理、红 出错、蓝 进行中。
import QtQuick
import onedesk.theme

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
    height: calloutCol.implicitHeight + Theme.space3 * 2
    radius: Theme.radiusControl
    color: Theme.statusBg

    Rectangle {
        width: Theme.space1
        height: parent.height - Theme.space2 * 2
        anchors.left: parent.left
        anchors.leftMargin: Theme.space2
        anchors.verticalCenter: parent.verticalCenter
        radius: width / 2
        color: callout.tone
    }

    Column {
        id: calloutCol
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        anchors.leftMargin: Theme.space5
        anchors.rightMargin: Theme.space4
        spacing: Theme.space1

        Text {
            width: parent.width
            text: callout.title
            wrapMode: Text.Wrap
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: Theme.weightSemibold
        }
        Text {
            width: parent.width
            visible: callout.body !== ""
            text: callout.body
            wrapMode: Text.Wrap
            color: Theme.text2
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
        OdButton {
            visible: callout.linkText !== ""
            text: callout.linkText
            onClicked: callout.linkActivated()
        }
    }
}
