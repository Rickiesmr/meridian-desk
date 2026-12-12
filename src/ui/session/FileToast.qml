// 控制端收到被控端拖来的文件时的提示（R-031）：串流时画面盖住了主窗口，所以是独立的顶层小窗，在屏幕右下角，
// 写“收到 文件名”，按钮打开所在文件夹（「下载」）。8 秒后自己收起；连着收到几个就换成最新的那个。
// 不抢焦点：串流窗口要一直拿着键盘鼠标。
import QtQuick
import QtQuick.Window
import meridiandesk.theme
import "../base"

Window {
    id: root

    /// 显示一次：文件名和所在文件夹（file:// 网址）
    function show(name, folderUrl) {
        fileName = name
        folder = folderUrl
        visible = true
        hideLater.restart()
    }

    /// 刚收到的文件名
    property string fileName
    /// 所在文件夹（file:// 网址）
    property string folder

    transientParent: null
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：程序不在前台时也显示（工具窗口默认会藏起来，后台模式从不在前台）
    color: "transparent"
    width: Theme.sizeNotice
    height: card.height
    x: Screen.virtualX + Screen.width - width - Theme.space4
    y: Screen.virtualY + Screen.height - height - Theme.space8

    Timer { id: hideLater; interval: Theme.durationSlow * 10; onTriggered: root.visible = false }

    Rectangle {
        id: card
        width: parent.width
        height: Math.max(row.implicitHeight, open.implicitHeight) + Theme.space3 * 2
        radius: Theme.radiusGroup
        color: Theme.streamBar
        border.width: 1
        border.color: Theme.streamButton

        Column {
            id: row
            anchors.left: parent.left
            anchors.right: open.left
            anchors.leftMargin: Theme.space4
            anchors.rightMargin: Theme.space3
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space1 / 2
            Text {
                width: parent.width
                text: qsTr("收到 %1").arg(root.fileName)
                elide: Text.ElideMiddle
                color: Theme.textOnAccent
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                font.weight: Theme.weightSemibold
            }
            Text {
                text: qsTr("已存进「下载」")
                color: Theme.textOnAccent
                opacity: 0.7
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
            }
        }
        OdButton {
            id: open
            anchors.right: parent.right
            anchors.rightMargin: Theme.space3
            anchors.verticalCenter: parent.verticalCenter
            kind: "hud"
            small: true
            text: qsTr("打开文件夹")
            onClicked: {
                Qt.openUrlExternally(root.folder)
                root.visible = false
            }
        }
    }
}
