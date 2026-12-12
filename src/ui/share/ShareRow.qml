// 分享管理页“已分享给”的一行（原型 renderShares 的 .li；R-006 第 3、4 条，K-06）：
// 左边头像圆（名字首字），中间名字和“已接受分享”，右边“总是允许”开关和“收回分享”。
// 收回要在 Tailscale 后台确认（软件不存 API 密钥，D-S2-6）：点了先在行下面展开说明，再点“打开后台并收回”去浏览器。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: row

    /// 显示名
    property string name
    /// 头像里的字
    property string initial
    /// 头像底色（Theme.tile*，按名单里的位置轮换）
    property color tint: Theme.tileOrange
    /// 打开了“总是允许”
    property bool always
    /// 拨了“总是允许”
    signal alwaysToggled(bool on)
    /// 确认收回：打开 Tailscale 后台本机的分享页
    signal revokeRequested()

    width: parent.width

    Item {
        width: parent.width
        implicitHeight: Math.max(texts.implicitHeight, Theme.sizeAvatar) + Theme.space3 + Theme.space2
        height: implicitHeight

        Rectangle {
            id: avatar
            width: Theme.sizeAvatar
            height: width
            radius: width / 2
            color: row.tint
            anchors.verticalCenter: parent.verticalCenter
            Text {
                anchors.centerIn: parent
                text: row.initial
                color: Theme.textOnAccent
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                font.weight: Theme.weightSemibold
            }
        }

        Column {
            id: texts
            anchors.left: avatar.right
            anchors.leftMargin: Theme.space3
            anchors.right: label.left
            anchors.rightMargin: Theme.space3
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space1 / 2
            Text {
                width: parent.width
                text: row.name
                elide: Text.ElideRight
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
            }
            Text {
                width: parent.width
                text: qsTr("已接受分享，能请求控制这台电脑")
                elide: Text.ElideRight
                color: Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
            }
        }

        Text {
            id: label
            anchors.right: sw.left
            anchors.rightMargin: Theme.space2
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("总是允许")
            color: Theme.text2
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
        }
        OdSwitch {
            id: sw
            anchors.right: revoke.left
            anchors.rightMargin: Theme.space4
            anchors.verticalCenter: parent.verticalCenter
            checked: row.always
            accessibleName: qsTr("总是允许 %1").arg(row.name)
            onToggled: (on) => row.alwaysToggled(on)
        }
        OdButton {
            id: revoke
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            small: true
            kind: "danger"
            text: qsTr("收回分享")
            onClicked: confirm.visible = !confirm.visible
        }
    }

    OdCallout {
        id: confirm
        width: parent.width
        visible: false
        tone: Theme.red
        title: qsTr("收回给 %1 的分享？").arg(row.name)
        body: qsTr("收回要在 Tailscale 后台确认，点下面的按钮会打开那一页。收回后 10 秒内：%1 的列表里这台电脑消失；正在进行的控制会断开；“总是允许”一并清除").arg(row.name)
        linkText: qsTr("打开后台并收回")
        onLinkActivated: {
            confirm.visible = false
            row.revokeRequested()
        }
    }
}
