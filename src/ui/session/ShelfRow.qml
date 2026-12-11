// 文件传输面板里的一行（R-035，FileShelfPanel）：文件名（太长时中间省略）、大小、「移除」。
import QtQuick
import onedesk.theme
import "../base"

Item {
    id: root

    /// 这个文件：{ id, name, sizeText }（FileShelf.files 的一项）
    required property var modelData
    /// 点了“移除”
    signal removeClicked()

    height: Math.max(name.implicitHeight, remove.height)

    Text {
        id: name
        anchors.left: parent.left
        anchors.right: size.left
        anchors.rightMargin: Theme.space2
        anchors.verticalCenter: parent.verticalCenter
        text: root.modelData.name
        elide: Text.ElideMiddle
        color: Theme.streamText
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }
    Text {
        id: size
        anchors.right: remove.left
        anchors.rightMargin: Theme.space2
        anchors.verticalCenter: parent.verticalCenter
        text: root.modelData.sizeText
        color: Theme.streamText
        opacity: 0.6
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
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
