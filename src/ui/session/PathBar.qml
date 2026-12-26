// 文件传输窗口每一半的导航（R-047）：返回、上一级、刷新、新建文件夹，和现在在哪（点开能跳到桌面、下载、各个磁盘）。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Row {
    id: root

    /// FilePane
    property var pane

    spacing: Theme.space1

    FileToolButton { id: tool; icon: Icons.left; name: qsTr("返回"); enabled: root.pane.canBack; onClicked: root.pane.back() }
    FileToolButton { icon: Icons.up; name: qsTr("上一级"); enabled: root.pane.canUp; onClicked: root.pane.up() }
    FileToolButton { icon: Icons.reload; name: qsTr("刷新"); onClicked: root.pane.refresh() }
    FileToolButton {
        icon: Icons.folderAdd
        name: qsTr("新建文件夹")
        enabled: root.pane.path !== ""
        onClicked: naming.open()
        Popup {
            id: naming
            y: parent.height + Theme.space1
            padding: Theme.space2
            focus: true
            onOpened: { folderName.text = ""; folderName.focusInput() }
            background: Rectangle {
                radius: Theme.radiusButton
                color: Theme.windowSolid
                border.width: 1
                border.color: Theme.hairline
            }
            contentItem: Row {
                spacing: Theme.space2
                OdTextField {
                    id: folderName
                    placeholder: qsTr("新文件夹的名字")
                    onAccepted: create.clicked()
                }
                OdButton {
                    id: create
                    small: true
                    text: qsTr("新建")
                    enabled: folderName.text.trim() !== ""
                    onClicked: if (enabled) {
                        root.pane.makeDir(folderName.text)
                        naming.close()
                    }
                }
            }
        }
    }
    OdSelect {
        height: tool.height
        width: parent.width - (tool.width + parent.spacing) * 4
        label: qsTr("位置")
        options: {
            const out = root.pane.places.map(p => ({ value: p.path, text: p.name }))
            if (!out.some(o => o.value === root.pane.path))
                out.unshift({ value: root.pane.path, text: root.pane.pathText || qsTr("此电脑") })
            return out
        }
        current: root.pane.path
        onActivated: value => root.pane.open(value)
    }
}
