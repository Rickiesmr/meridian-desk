// 本机设置的「组网账号」一节（R-042，2026-12-14 用户：“还有个注销账号授权功能没有做”）：显示登录的 Tailscale 账号和
// 本机组网地址，「退出登录」先在下面展开确认（退出后这台电脑从组网下线，主人自己的其他电脑也连不上它），点确认才退。
// 退出成功后 Shell 重新推登录向导，可以换账号登录。被控期间、不在这台电脑前（别的会话）组网服务会拒绝（单向门 U-7）。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// WizardModel：loggedIn、displayName、address、logoutBusy、logoutError、logout()
    property var account

    spacing: Theme.space2
    topPadding: Theme.space3
    bottomPadding: Theme.space3

    Item {
        width: parent.width
        height: Math.max(info.implicitHeight, outButton.height)

        Column {
            id: info
            anchors.left: parent.left
            anchors.right: outButton.left
            anchors.rightMargin: Theme.space3
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space1
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: root.account.loggedIn ? root.account.displayName : qsTr("没登录")
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                font.weight: Theme.weightSemibold
            }
            Text {
                width: parent.width
                visible: root.account.loggedIn && root.account.address !== ""
                text: qsTr("本机组网地址 %1").arg(root.account.address)
                color: Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
            }
        }
        OdButton {
            id: outButton
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("退出登录")
            kind: "danger"
            small: true
            visible: root.account.loggedIn
            loading: root.account.logoutBusy
            enabled: !confirm.visible
            onClicked: confirm.visible = true
        }
    }

    OdCallout {
        id: confirm
        width: parent.width
        visible: false
        tone: Theme.orange
        title: qsTr("确认退出组网登录")
        body: qsTr("退出后这台电脑从组网下线：你的其他电脑看不到、也连不上它，Tailscale 后台里这台显示为已退出。退出后回到登录页，可以换别的账号登录。")
        linkText: qsTr("退出登录")
        onLinkActivated: {
            confirm.visible = false
            root.account.logout()
        }
    }

    Text {
        width: parent.width
        visible: root.account.logoutError !== ""
        text: root.account.logoutError
        color: Theme.red
        wrapMode: Text.Wrap
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        Accessible.role: Accessible.AlertMessage
        Accessible.name: text
    }
}
