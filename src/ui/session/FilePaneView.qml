// 文件传输窗口的一半（R-047）：是哪台电脑、发送按钮、返回 / 上一级 / 刷新 / 新建文件夹、位置，下面是文件列表。
// 左边本机、右边远端用同一个组件，差别只有按钮的方向。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import "../base"

Item {
    id: root

    /// FilePane
    property var pane
    /// 哪台电脑的名字
    property string title
    /// 名字后面的灰字（“远端”）
    property string side
    /// 这一半是远端：发送按钮朝左、写“接收”
    property bool remote
    /// 点了发送 / 接收
    signal moveRequested()

    /// 列表拿到键盘
    function focusList() { list.forceActiveFocus() }

    readonly property bool showType: width > Theme.sizeSettings * 0.7

    Column {
        id: head
        width: parent.width
        spacing: Theme.space2

        Item {
            width: parent.width
            height: move.height
            Text {
                id: titleText
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, parent.width - move.width - sideText.width - Theme.space2 * 2)
                text: root.title
                elide: Text.ElideRight
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCallout
                font.weight: Theme.weightSemibold
            }
            Text {
                id: sideText
                anchors.left: titleText.right
                anchors.leftMargin: Theme.space2
                anchors.baseline: titleText.baseline
                text: root.side
                color: Theme.text3
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
            }
            OdButton {
                id: move
                anchors.right: parent.right
                small: true
                enabled: !!root.pane && root.pane.selectedCount > 0
                kind: enabled ? "primary" : "normal"
                text: root.remote ? qsTr("← 接收") : qsTr("发送 →")
                accessibleName: root.remote ? qsTr("把选中的接收到本机") : qsTr("把选中的发送到远端")
                onClicked: root.moveRequested()
            }
        }

        PathBar {
            width: parent.width
            pane: root.pane
        }
    }

    Rectangle {
        anchors.top: head.bottom
        anchors.topMargin: Theme.space2
        anchors.bottom: foot.top
        anchors.bottomMargin: Theme.space1
        width: parent.width
        radius: Theme.radiusGroup
        color: Theme.card
        border.width: 1
        border.color: Theme.hairline

        FileHeader {
            id: header
            x: Theme.space1
            width: parent.width - Theme.space1 * 2
            pane: root.pane
            showType: root.showType
        }
        ListView {
            id: list
            anchors.fill: parent
            anchors.topMargin: header.height + 1
            anchors.margins: Theme.space1
            clip: true
            model: root.pane
            boundsBehavior: Flickable.StopAtBounds
            activeFocusOnTab: true
            opacity: root.pane.loading ? 0.5 : 1
            ScrollBar.vertical: ScrollBar {}
            Accessible.role: Accessible.List
            Accessible.name: qsTr("%1 的文件").arg(root.title)
            Connections {  // 换了文件夹、换了排序：键盘停的那一行跟着文件走，不是跟着行号
                target: root.pane
                function onModelReset() { list.currentIndex = root.pane.anchorRow() }
            }
            Keys.onReturnPressed: root.pane.activate(currentIndex)
            Keys.onSpacePressed: root.pane.toggle(currentIndex)
            Keys.onBackPressed: root.pane.up()
            Keys.onPressed: e => {
                if (e.key === Qt.Key_Backspace) root.pane.up()
                else if (e.matches(StandardKey.SelectAll)) root.pane.selectAll(true)
                else return
                e.accepted = true
            }
            delegate: FileRow {
                width: list.width
                pane: root.pane
                showType: root.showType
                focused: list.activeFocus && list.currentIndex === index
            }
        }
        Text {
            anchors.centerIn: parent
            width: parent.width - Theme.space6 * 2
            visible: root.pane.count === 0
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: root.pane.loading ? qsTr("正在读取…") : root.pane.error ? "" : qsTr("这个文件夹是空的")
            color: Theme.text3
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
        }
    }

    Text {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        elide: Text.ElideRight
        text: root.pane.error ? root.pane.error
              : root.pane.selectedCount > 0 ? qsTr("已选 %1 项").arg(root.pane.selectedCount)
              : root.pane.path === "" ? qsTr("没打开文件夹时，传来的文件存进「下载」")
              : root.pane.truncated ? qsTr("东西太多，只列了前 %1 项").arg(root.pane.count) : qsTr("%1 项").arg(root.pane.count)
        color: root.pane.error ? Theme.red : Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
        Accessible.role: root.pane.error ? Accessible.AlertMessage : Accessible.StaticText
        Accessible.name: text
    }
}
