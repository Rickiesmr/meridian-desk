// 文件传输面板“从对方拿文件”里的一行（R-035 反方向）：对方复制的文件带「下载」，下载中显示进度，
// 存好了显示“已存进「下载」”、按钮换成「打开文件夹」。被控端拖到发送浮窗、直接存下的文件（R-031）也用它，一来就是存好的。
// 文字取自 errors.md「文件传输」。
import QtQuick
import meridiandesk.theme
import "../base"

Item {
    id: root

    /// 一个文件：{ name, sizeText, state（ready / downloading / saved）, progress, folderUrl }
    required property var modelData

    /// 点了「下载」
    signal fetch()

    /// 这一行的状态：ready / downloading / saved（直接发来的文件没有 state，算存好的）
    readonly property string phase: modelData.state || "saved"

    height: Math.max(info.implicitHeight, action.height)

    Column {
        id: info
        anchors.left: parent.left
        anchors.right: action.left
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
            text: root.modelData.sizeText + "  " + (root.phase === "saved" ? qsTr("已存进「下载」")
                : root.phase === "downloading" ? qsTr("正在下载，%1%").arg(Math.floor(root.modelData.progress * 100)) : "")
            color: root.phase === "saved" ? Theme.streamGreen : Theme.streamText
            opacity: root.phase === "saved" ? 1 : 0.75
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
        }
    }
    OdButton {
        id: action
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        kind: "hud"
        small: true
        enabled: root.phase !== "downloading"
        text: root.phase === "saved" ? qsTr("打开文件夹") : qsTr("下载")
        accessibleName: root.phase === "saved" ? qsTr("打开 %1 所在的文件夹").arg(root.modelData.name)
                                               : qsTr("下载 %1").arg(root.modelData.name)
        onClicked: root.phase === "saved" ? Qt.openUrlExternally(root.modelData.folderUrl) : root.fetch()
    }
}
