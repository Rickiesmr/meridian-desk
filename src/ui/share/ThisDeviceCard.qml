// 分享管理页顶上的「本设备」卡（R-029，用户 2026-12-11 要像 UU 远程：一眼看到本机、开关和邀请按钮）。
// 上一行：“本设备”和「允许别人控制」开关（就是 HostModel 的允许被控，和侧栏本机卡片同一个开关）；
// 下一行：本机名字（大字）、组网地址，右边「邀请别人控制」——在浏览器打开 Tailscale 里这台电脑的分享窗口。
import QtQuick
import meridiandesk.theme
import "../base"

Rectangle {
    id: root

    /// 本机名字
    property string name
    /// 本机组网地址（100.x）
    property string address
    /// HostModel：允许被控开关
    property var host
    /// 点了「邀请别人控制」
    signal inviteRequested()

    readonly property bool loaded: host && host.loaded

    width: parent ? parent.width : 0
    height: head.height + 1 + bodyRow.height
    radius: Theme.radiusGroup
    color: Theme.card
    border.width: 1
    border.color: Theme.hairline

    Item {
        id: head
        width: parent.width
        height: Theme.sizeIconBox + Theme.space3 * 2
        Text {
            anchors.left: parent.left
            anchors.leftMargin: Theme.space4
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("本设备")
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontTitle3
            font.weight: Theme.weightSemibold
            Accessible.role: Accessible.Heading
        }
        Text {
            anchors.right: allow.left
            anchors.rightMargin: Theme.space3
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("允许别人控制")
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
        }
        OdSwitch {
            id: allow
            anchors.right: parent.right
            anchors.rightMargin: Theme.space4
            anchors.verticalCenter: parent.verticalCenter
            enabled: root.loaded
            checked: root.loaded && root.host.allowControl
            accessibleName: qsTr("允许别人控制")
            onToggled: on => root.host.setAllowControl(on)
        }
    }

    Rectangle {
        y: head.height
        width: parent.width
        height: 1
        color: Theme.hairline
    }

    Item {
        id: bodyRow
        y: head.height + 1
        width: parent.width
        height: info.implicitHeight + Theme.space4 * 2
        Column {
            id: info
            anchors.left: parent.left
            anchors.leftMargin: Theme.space4
            anchors.right: invite.left
            anchors.rightMargin: Theme.space4
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space1
            Text {
                text: qsTr("这台电脑")
                color: Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
            }
            Text {
                width: parent.width
                text: root.name
                elide: Text.ElideRight
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontTitle1
                font.weight: Theme.weightSemibold
            }
            Text {
                text: root.address !== "" ? qsTr("组网地址 %1").arg(root.address) : ""
                color: Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
            }
        }
        OdButton {
            id: invite
            anchors.right: parent.right
            anchors.rightMargin: Theme.space4
            anchors.verticalCenter: parent.verticalCenter
            kind: "primary"
            text: qsTr("邀请别人控制")
            onClicked: root.inviteRequested()
        }
    }
}
