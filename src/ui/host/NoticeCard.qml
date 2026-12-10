// 一张系统通知卡片（原型 .ntf；design.md 3b NoticeStack；R-013 掉线和过期提醒、R-019 iPhone 配对提醒）。
// 左边一体远控的小图标，标题、正文，可选一个按钮（打开网址），右上角 × 关掉。由 NoticeStack 放在屏幕右上角。
import QtQuick
import onedesk.theme

Rectangle {
    id: card

    /// 标题（如“办公室电脑 离线了”）
    property string title
    /// 正文
    property string text
    /// 按钮的字；为空时不显示按钮
    property string linkText
    /// 点了按钮
    signal linkActivated()
    /// 点了 ×
    signal dismissed()

    width: Theme.sizeNotice
    height: row.implicitHeight + Theme.space3 * 2
    radius: Theme.radiusNotice
    color: Theme.hud
    border.width: 1
    border.color: Theme.hairline
    Accessible.role: Accessible.AlertMessage
    Accessible.name: card.title + "。" + card.text

    Row {
        id: row
        x: Theme.space3 + 2
        y: Theme.space3
        width: parent.width - x * 2
        spacing: Theme.space2 + 2

        Rectangle {
            id: logo
            width: Theme.sizeNoticeLogo
            height: width
            radius: Theme.radiusControl
            gradient: Gradient {
                orientation: Gradient.Vertical
                GradientStop { position: 0; color: Theme.logoTop }
                GradientStop { position: 1; color: Theme.logoBottom }
            }
            Text {
                anchors.centerIn: parent
                text: qsTr("一")
                color: Theme.textOnAccent
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
                font.weight: Theme.weightBold
            }
        }

        Column {
            width: row.width - logo.width - close.width - row.spacing * 2
            spacing: Theme.space1 / 2
            Text {
                width: parent.width
                text: card.title
                color: Theme.text1
                wrapMode: Text.Wrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                font.weight: Theme.weightSemibold
            }
            Text {
                width: parent.width
                text: card.text
                color: Theme.text2
                wrapMode: Text.Wrap
                lineHeight: 1.2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
            }
            Text {
                visible: card.linkText !== ""
                topPadding: Theme.space1
                text: card.linkText
                color: Theme.link  // 深色卡片上 accent 对比度不够 4.5:1，文字链接用更亮的蓝
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                Accessible.role: Accessible.Link
                Accessible.name: card.linkText
                Accessible.onPressAction: card.linkActivated()
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: card.linkActivated()
                }
            }
        }

        Text {
            id: close
            text: "×"
            color: Theme.text3
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("关闭通知")
            Accessible.onPressAction: card.dismissed()
            MouseArea {
                anchors.fill: parent
                anchors.margins: -Theme.space1
                cursorShape: Qt.PointingHandCursor
                onClicked: card.dismissed()
            }
        }
    }
}
