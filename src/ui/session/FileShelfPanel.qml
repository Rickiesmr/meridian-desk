// 串流工具条的“文件传输”面板（R-035；用户 2026-12-11：“点击文件传输下拉出一个窗口，然后可以ctrl+v把文件传输到此，
// 然后另外一台设备可以下载文件，也支持拖拽文件到文件传输，然后不止传输一个，当关闭远程后，文件传输的内容清空”）。
// 拖文件进来、按 Ctrl+V 或点「粘贴」放上资源管理器里复制的文件，一次可以多个；列在这里，每个可移除。
// 刚在远程画面里复制了对方的文件时，Ctrl+V 是把那些列进“从对方拿文件”（FileShelf::paste 比先后）。
// 鼠标移进面板就拿键盘焦点：用户的习惯是“鼠标移到文件传输窗口按 Ctrl+V”（2026-12-11），不用先点一下。
// 清单由 FileShelf（C++）同步给对方，对方在发送浮窗里点下载才发；每个文件下面写对方下载到哪一步。
// 下半截“从对方拿文件”（ShelfReceived）列出对方复制的文件（点了下载）和这次收到的。文字取自 errors.md「文件传输」。
import QtQuick
import meridiandesk.theme
import "../base"

FocusScope {
    id: root

    /// FileShelf（SessionModel.shelf）
    property var shelf
    /// 按了粘贴但剪贴板里没有文件
    property bool nothingToPaste
    /// 点了“收起”
    signal closeRequested()
    /// 正拖着文件停在面板的放置区上（工具条据此不在拖放途中把面板收掉）
    readonly property bool dragOver: drop.containsDrag

    readonly property var files: shelf ? shelf.files : []

    implicitHeight: col.implicitHeight
    onVisibleChanged: if (visible) {
        nothingToPaste = false
        forceActiveFocus()
    }
    Keys.onPressed: e => {
        if (e.matches(StandardKey.Paste)) {
            root.paste()
            e.accepted = true
        }
    }

    /// 放上剪贴板里复制的文件
    function paste() {
        root.nothingToPaste = !root.shelf.paste()
    }

    TapHandler {  // 点面板任何地方都让它拿键盘焦点，Ctrl+V 才进得来
        onTapped: root.forceActiveFocus()
    }
    HoverHandler {
        onHoveredChanged: if (hovered) {
            root.Window.window.requestActivate()
            root.forceActiveFocus()
        }
    }

    Column {
        id: col
        width: parent.width
        spacing: Theme.space3

        Item {
            width: parent.width
            height: Math.max(title.implicitHeight, buttons.height)
            Text {
                id: title
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("文件传输")
                color: Theme.streamText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                font.weight: Theme.weightSemibold
            }
            Row {
                id: buttons
                anchors.right: parent.right
                spacing: Theme.space2
                OdButton {
                    kind: "hud"
                    small: true
                    text: qsTr("粘贴")
                    Accessible.description: qsTr("同 Ctrl/Command+V：放上本机复制的文件，或列出刚在远程画面里复制的对方文件")
                    onClicked: root.paste()
                }
                OdButton {
                    kind: "hud"
                    small: true
                    text: qsTr("收起")
                    onClicked: root.closeRequested()
                }
            }
        }

        Text {  // 文件去了哪里：对方不在这个面板里下载，在他自己屏幕右侧的浮窗里
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("在远程画面右侧的「发送文件」浮窗里点「下载」，存进那台电脑的「下载」；你自己点、对方点都行")
            color: Theme.streamText
            opacity: 0.75
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
        }

        Rectangle {  // 放文件的地方：拖进来时高亮
            width: parent.width
            height: Math.max(list.implicitHeight, empty.implicitHeight) + Theme.space3 * 2
            radius: Theme.radiusGroup
            color: drop.containsDrag ? Theme.streamButton : "transparent"
            border.width: 1
            border.color: drop.containsDrag ? Theme.accent : Theme.streamButton

            Text {
                id: empty
                visible: root.files.length === 0
                anchors.centerIn: parent
                width: parent.width - Theme.space4 * 2
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("把文件拖到这里，或按 Ctrl/Command+V 粘贴，对方就能下载")
                color: Theme.streamText
                opacity: 0.75
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
            }
            Column {
                id: list
                x: Theme.space3
                y: Theme.space3
                width: parent.width - Theme.space3 * 2
                spacing: Theme.space2
                Repeater {
                    model: root.files
                    ShelfRow {
                        width: list.width
                        onRemoveClicked: root.shelf.remove(modelData.id)
                    }
                }
            }
            DropArea {
                id: drop
                anchors.fill: parent
                onDropped: d => {
                    root.shelf.add(d.urls)
                    d.acceptProposedAction()
                    // 拖放时系统不给激活，松手后拿回来：工具条要先激活过，点别处“失去激活”时面板才收得回（2026-12-14 用户）
                    root.Window.window.requestActivate()
                    root.forceActiveFocus()
                }
            }
        }

        Text {  // 出错、剪贴板里没文件：同一行，出错优先
            width: parent.width
            visible: text !== ""
            wrapMode: Text.Wrap
            text: root.shelf && root.shelf.message ? root.shelf.message
                : root.nothingToPaste ? qsTr("没有复制的文件：先选中文件按 Ctrl/Command+C，本机或远程画面里都行") : ""
            color: root.shelf && root.shelf.message ? Theme.red : Theme.streamText
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
        Rectangle {  // 两个方向之间的分隔线
            width: parent.width
            height: 1
            color: Theme.streamButton
        }
        ShelfReceived {
            width: parent.width
            peerFiles: root.shelf ? root.shelf.peerFiles : []
            files: root.shelf ? root.shelf.received : []
            onFetch: id => root.shelf.fetch(id)
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("断开后列表会清空，文件还在你电脑原处")
            color: Theme.streamText
            opacity: 0.6
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
        }
    }
}
