// 文件传输窗口（R-047）：用户 2026-12-26：“发送文件不要了，换成 uu 远程这样，专门做一个文件传输窗口”。
// 左边本机、右边远端，下面是传输列表。普通窗口，能缩放、最小化，和远程画面并排放着用。
// 关掉只是不看：在传的接着传（控制中心按钮上有个数），再打开还在原来的文件夹。会话结束时由 SessionLayer 关。
import QtQuick
import QtQuick.Window
import meridiandesk.theme

Window {
    id: root

    /// FileTransfer（SessionModel.transfer）
    property var transfer
    /// 远端的名字
    property string deviceName

    /// 打开（已经开着就提到前面）；beside 是串流窗口的位置，area 是它在哪块屏幕：第一次盖在它中间
    function open(beside, area) {
        if (!placed && beside.width > 0) {
            x = Math.max(area.virtualX, beside.x + (beside.width - width) / 2)
            y = Math.max(area.virtualY + Theme.space10, beside.y + (beside.height - height) / 2)
        }
        placed = true
        transfer.opened()
        if (visibility === Window.Minimized) showNormal()
        else show()
        raise()
        requestActivate()
        localPane.focusList()
    }
    /// 摆过位置了：之后用户拖到哪就在哪
    property bool placed: false

    transientParent: null  // 由设备页建出来，但不跟着主窗口最小化
    title: qsTr("文件传输：%1").arg(deviceName)
    width: Math.min(Theme.sizeWindowWidth, Screen.desktopAvailableWidth - Theme.space10)
    height: Math.min(Theme.sizeWindowHeight, Screen.desktopAvailableHeight - Theme.space10 * 2)
    minimumWidth: Theme.sizeWindowMinWidth
    minimumHeight: Theme.sizeWindowMinHeight
    color: Theme.windowSolid

    Shortcut { sequences: [StandardKey.Paste]; onActivated: root.transfer.paste() }
    Shortcut { sequences: [StandardKey.Close]; onActivated: root.close() }

    Item {
        anchors.fill: parent
        anchors.margins: Theme.space4

        FilePaneView {
            id: localPane
            width: (parent.width - Theme.space4) / 2
            anchors.top: parent.top
            anchors.bottom: list.top
            anchors.bottomMargin: Theme.space3
            pane: root.transfer.local
            title: qsTr("本机")
            onMoveRequested: root.transfer.send()
        }
        FilePaneView {
            id: remotePane
            width: localPane.width
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: localPane.bottom
            pane: root.transfer.remote
            title: root.deviceName
            side: qsTr("远端")
            remote: true
            onMoveRequested: root.transfer.fetch()

            DropArea {  // 从资源管理器、访达拖进来：发到远端正看着的文件夹
                id: drop
                anchors.fill: parent
                keys: ["text/uri-list"]
                onDropped: d => {
                    root.transfer.sendUrls(d.urls)
                    d.accept(Qt.CopyAction)  // 一定是复制：接受成“移动”的话，资源管理器会把原文件删掉
                }
                Rectangle {
                    anchors.fill: parent
                    visible: drop.containsDrag
                    radius: Theme.radiusGroup
                    color: Theme.tintBlue
                    border.width: Theme.space1 / 2
                    border.color: Theme.accent
                }
            }
        }
        TransferList {
            id: list
            anchors.bottom: parent.bottom
            width: parent.width
            height: parent.height * 0.32
            queue: root.transfer.queue
        }
    }
}
