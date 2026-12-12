// 本机设置顶上的“可以更新”卡片（原型 renderSettings 的 S.updateTo 卡片；design.md 3b HostSettingsPage；R-014，K-12）。
// 只有发布页上有比本机新的版本时才显示：蓝色下载图标、“Meridian Desk 0.2.0 可以更新”、更新说明加“设置都会保留”，右边“更新”。
// 点了以后按钮转圈（下载、校验要一阵），结束后在下面写结果：成功说正在安装，失败写错误码对应的话（签名不对、包被换过等）。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Item {
    id: card

    /// AboutModel：updateVersion、updateNotes、updateBusy、updateMessage、updateOk、applyUpdate
    property var about

    implicitHeight: Math.max(texts.implicitHeight, Theme.sizeTileIcon) + Theme.space3 + Theme.space2

    Rectangle {
        id: tileBox
        width: Theme.sizeTileIcon
        height: width
        radius: Theme.radiusControl - 1
        color: Theme.tileBlue
        anchors.left: parent.left
        anchors.top: texts.top
        OdIcon {
            anchors.centerIn: parent
            width: Theme.sizeNavIcon
            height: width
            strokeWidth: 1.8
            color: Theme.textOnAccent
            path: Icons.download
        }
    }

    Column {
        id: texts
        anchors.left: tileBox.right
        anchors.leftMargin: Theme.space3
        anchors.right: go.left
        anchors.rightMargin: Theme.space4
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.space1 / 2

        Text {
            text: qsTr("Meridian Desk %1 可以更新").arg(card.about.updateVersion)
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            Accessible.role: Accessible.Heading
        }
        Text {
            width: parent.width
            // 中文说明以全角句号等收尾时直接接，否则空一格（同组网服务 node/update.go noteSep）
            text: card.about.updateNotes + (/[。！？]$/.test(card.about.updateNotes) || card.about.updateNotes === "" ? "" : " ")
                  + qsTr("更新后设置、配对、分享和系统授权都会保留。")
            color: Theme.text2
            wrapMode: Text.Wrap
            lineHeight: 1.25
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
        }
        Text {
            width: parent.width
            visible: card.about.updateMessage !== ""
            text: card.about.updateMessage
            color: card.about.updateOk ? Theme.green : Theme.red
            wrapMode: Text.Wrap
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
            Accessible.role: Accessible.AlertMessage
        }
    }

    OdButton {
        id: go
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        text: qsTr("更新")
        kind: "primary"
        small: true
        loading: card.about.updateBusy
        enabled: !card.about.updateOk
        onClicked: card.about.applyUpdate()
    }
}
