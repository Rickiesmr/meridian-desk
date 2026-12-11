// 文件传输面板下半截“从对方拿文件”（R-035 补充；用户 2026-12-11：“被控端要拉文件到控制端电脑，又要怎么拉”）。
// 这个方向走 R-031：在远程画面里把对方的文件拖到对方屏幕右侧的「发送文件」浮窗，自动存进本机「下载」。
// 这里写明怎么做，并列出这次会话已收到的文件，每个带「打开文件夹」；断开后和上半截一起清空。文字取自 errors.md「文件传输」。
import QtQuick
import onedesk.theme
import "../base"

Column {
    id: root

    /// 这次会话收到的文件：[{ name, sizeText, folderUrl }]（FileShelf.received）
    property var files: []

    spacing: Theme.space2

    Text {
        text: qsTr("从对方拿文件")
        color: Theme.streamText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        font.weight: Theme.weightSemibold
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("在远程画面里把对方的文件拖到右侧「发送文件」浮窗，会存进你的「下载」")
        color: Theme.streamText
        opacity: 0.75
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
    }
    Repeater {
        model: root.files
        Item {
            /// 收到的这个文件（files 的一项）
            required property var modelData
            width: root.width
            height: Math.max(got.implicitHeight, open.height)
            Column {
                id: got
                anchors.left: parent.left
                anchors.right: open.left
                anchors.rightMargin: Theme.space2
                anchors.verticalCenter: parent.verticalCenter
                Text {
                    width: parent.width
                    text: modelData.name
                    elide: Text.ElideMiddle
                    color: Theme.streamText
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontFootnote
                }
                Text {
                    text: modelData.sizeText + "  " + qsTr("已存进「下载」")
                    color: Theme.streamGreen
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontCaption
                }
            }
            OdButton {
                id: open
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                kind: "hud"
                small: true
                text: qsTr("打开文件夹")
                accessibleName: qsTr("打开 %1 所在的文件夹").arg(modelData.name)
                onClicked: Qt.openUrlExternally(modelData.folderUrl)
            }
        }
    }
}
