// 传输列表的一行（R-047）：名字、到哪一步、大小、从哪到哪，右边能暂停、继续（没传成的是重试）、取消。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Item {
    id: root

    /// TransferQueue
    property var queue

    // 以下是 TransferQueue 的角色
    required property string jobId  // 编号
    required property string name  // 文件或文件夹名
    required property bool isFolder  // 是文件夹
    required property bool toRemote  // 发往远端
    required property string step  // waiting / running / paused / done / failed
    required property string stateText  // 状态那一格的字
    required property real progress  // 0 到 1
    required property string sizeText  // 大小
    required property string fromText  // 从哪
    required property string toText  // 到哪
    readonly property bool live: step === "waiting" || step === "running"

    height: Theme.sizeButtonHeight
    Accessible.role: Accessible.ListItem
    Accessible.name: [name, stateText, sizeText].join("，")

    /// 一格字，宽度是总宽的几分之几
    component Cell: Text {
        height: root.height
        verticalAlignment: Text.AlignVCenter
        rightPadding: Theme.space3
        elide: Text.ElideMiddle
        color: Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        // 没传成的原因、长文件名常常放不下：指着时出全文
        ToolTip.visible: truncated && point.hovered
        ToolTip.delay: Theme.durationSelect
        ToolTip.text: text
        HoverHandler { id: point }
    }

    Row {
        id: cells
        readonly property real room: root.width - buttons.width
        Item {
            width: cells.room * 0.24
            height: root.height
            OdIcon {
                id: glyph
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.sizeNavIcon
                height: width
                path: root.isFolder ? Icons.folder : Icons.file
                color: root.isFolder ? Theme.navIcon : Theme.text2
            }
            Cell {
                x: glyph.width + Theme.space2
                width: parent.width - x
                text: root.name
                color: Theme.text1
            }
        }
        Item {
            width: cells.room * 0.26
            height: root.height
            Cell {
                width: parent.width
                height: parent.height - (bar.visible ? Theme.space2 : 0)
                text: root.stateText
                elide: Text.ElideRight
                color: root.step === "failed" ? Theme.red : root.step === "done" ? Theme.green : Theme.text2
            }
            Rectangle {  // 进度条
                id: bar
                visible: root.live || root.step === "paused"
                anchors.bottom: parent.bottom
                anchors.bottomMargin: Theme.space1
                width: parent.width - Theme.space3
                height: Theme.sizeSpinnerStroke
                radius: height / 2
                color: Theme.track
                Rectangle {
                    width: parent.width * Math.max(0, Math.min(1, root.progress))
                    height: parent.height
                    radius: parent.radius
                    color: root.live ? Theme.accent : Theme.text3
                }
            }
        }
        Cell { width: cells.room * 0.12; text: root.sizeText; elide: Text.ElideRight }
        Cell { width: cells.room * 0.19; text: root.fromText }
        Cell { width: cells.room * 0.19; text: root.toText }
    }

    Row {
        id: buttons
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: Theme.sizeControlHeight * 2
        layoutDirection: Qt.RightToLeft
        FileToolButton {
            icon: Icons.close
            name: root.step === "done" ? qsTr("从列表去掉") : qsTr("取消")
            onClicked: root.queue.cancel(root.jobId)
        }
        FileToolButton {
            visible: root.step !== "done"
            icon: root.live ? Icons.pause : root.step === "failed" ? Icons.reload : Icons.play
            name: root.live ? qsTr("暂停") : root.step === "failed" ? qsTr("重试") : qsTr("继续")
            onClicked: root.live ? root.queue.pause(root.jobId) : root.queue.resume(root.jobId)
        }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.hairline
    }
}
