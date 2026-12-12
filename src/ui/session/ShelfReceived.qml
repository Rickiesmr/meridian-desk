// 文件传输面板下半截“从对方拿文件”（R-035 补充；用户 2026-12-11：“被控端要拉文件到控制端电脑，又要怎么拉”
// “被控制端无法将资料放到文件传输上面”）。
// 在远程画面里选中对方的文件按 Ctrl+C，再在这个面板里按 Ctrl+V（用户 2026-12-11 要的“复制、粘贴”顺序），这里列出、
// 每个带「下载」，存进本机「下载」。没按 Ctrl+V 前对方复制的先不列（FileShelf::paste）。
// 不教人拖到对方的「发送文件」浮窗：拖进去是被控端往这边发，控制者在远程画面里拖不出本机的文件。
// 对方电脑前的人拖到浮窗、直接发来的文件（R-031）也列在这里。断开后和上半截一起清空。文字取自 errors.md「文件传输」。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// 对方复制、可以下载的文件（FileShelf.peerFiles）
    property var peerFiles: []
    /// 对方直接发来、已存下的文件：[{ name, sizeText, folderUrl }]（FileShelf.received）
    property var files: []

    /// 点了某个对方文件的「下载」
    signal fetch(string id)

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
        text: qsTr("在远程画面里选中对方的文件按 Ctrl/Command+C，再在这里按 Ctrl/Command+V，就会列在这里，点「下载」存进你的「下载」")
        color: Theme.streamText
        opacity: 0.75
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
    }
    Repeater {
        model: root.peerFiles
        ShelfPeerRow {
            width: root.width
            onFetch: root.fetch(modelData.id)
        }
    }
    Repeater {
        model: root.files
        ShelfPeerRow {
            width: root.width
        }
    }
}
