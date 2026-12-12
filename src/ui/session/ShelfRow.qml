// 文件传输面板里的一行（R-035，FileShelfPanel）：文件名（太长时中间省略），下面是大小和对方下载到哪一步，右边「移除」。
// 下载状态让放文件的人知道对方拿没拿到（用户 2026-12-11：“我是在控制端电脑粘贴的文件，那如何给到被控端下载”）。
import QtQuick
import meridiandesk.theme
import "../base"

Item {
    id: root

    /// 这个文件：{ id, name, sizeText, state, progress }（FileShelf.files 的一项）
    required property var modelData
    /// 点了“移除”
    signal removeClicked()

    height: Math.max(texts.implicitHeight, remove.height)

    Column {
        id: texts
        anchors.left: parent.left
        anchors.right: remove.left
        anchors.rightMargin: Theme.space2
        anchors.verticalCenter: parent.verticalCenter
        Text {
            width: parent.width
            text: root.modelData.name
            elide: Text.ElideMiddle
            color: Theme.streamText
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
        Text {
            width: parent.width
            text: root.modelData.sizeText + "  " + (root.modelData.state === "downloading"
                    ? qsTr("对方正在下载 %1%").arg(Math.floor(root.modelData.progress * 100))
                    : root.modelData.state === "done" ? qsTr("对方已下载") : qsTr("等对方下载"))
            elide: Text.ElideRight
            color: root.modelData.state === "done" ? Theme.streamGreen : Theme.streamText
            opacity: root.modelData.state === "waiting" ? 0.6 : 1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
        }
    }
    OdButton {
        id: remove
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        kind: "hud"
        small: true
        text: qsTr("移除")
        accessibleName: qsTr("移除 %1").arg(root.modelData.name)
        onClicked: root.removeClicked()
    }
}
