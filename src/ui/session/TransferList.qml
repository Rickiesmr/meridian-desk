// 文件传输窗口下半的传输列表（R-047）：每个在传、传完、没传成的一行，上面是对全部的操作。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import "../base"

Item {
    id: root

    /// TransferQueue
    property var queue

    Item {
        id: head
        width: parent.width
        height: actions.height
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: root.queue.unfinished > 0 ? qsTr("传输列表　还有 %1 个没传完").arg(root.queue.unfinished) : qsTr("传输列表")
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: Theme.weightSemibold
        }
        Row {
            id: actions
            anchors.right: parent.right
            spacing: Theme.space2
            OdButton { small: true; text: qsTr("全部暂停"); enabled: root.queue.unfinished > 0; onClicked: root.queue.pauseAll() }
            OdButton { small: true; text: qsTr("全部开始"); enabled: root.queue.count > 0; onClicked: root.queue.resumeAll() }
            OdButton { small: true; text: qsTr("全部取消"); enabled: root.queue.unfinished > 0; onClicked: root.queue.cancelAll() }
            OdButton { small: true; text: qsTr("清除完结任务"); enabled: root.queue.count > root.queue.unfinished; onClicked: root.queue.clearFinished() }
        }
    }

    Rectangle {
        anchors.top: head.bottom
        anchors.topMargin: Theme.space2
        anchors.bottom: parent.bottom
        width: parent.width
        radius: Theme.radiusGroup
        color: Theme.card
        border.width: 1
        border.color: Theme.hairline

        ListView {
            id: list
            anchors.fill: parent
            anchors.leftMargin: Theme.space3
            anchors.rightMargin: Theme.space3
            anchors.topMargin: Theme.space1
            anchors.bottomMargin: Theme.space1
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: root.queue
            ScrollBar.vertical: ScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: qsTr("传输列表")
            /// 上次有几行
            property int before: 0
            onCountChanged: {
                if (count > before) positionViewAtEnd()  // 新加的在最下面；取消一行时不跳，免得鼠标下换成别的任务
                before = count
            }
            delegate: TransferRow {
                width: list.width
                queue: root.queue
            }
        }
        Text {
            anchors.centerIn: parent
            visible: root.queue.count === 0
            text: qsTr("选中文件或文件夹，点「发送」或「接收」。也可以把文件拖到右边，或复制后在这里粘贴")
            width: Math.min(implicitWidth, parent.width - Theme.space6 * 2)
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            color: Theme.text3
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
    }
}
