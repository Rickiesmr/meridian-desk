// 文件列表的一行（R-047）。单击只选它，Ctrl（Mac 是 Command）加选，Shift 连选，点前面的方框也是加选；双击文件夹、磁盘进去。
// 磁盘和常用文件夹不能勾：整个磁盘传过去多半是点错了。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Rectangle {
    id: root

    /// FilePane
    property var pane
    /// 窄的时候不列“类型”
    property bool showType: true
    /// 键盘停在这一行
    property bool focused

    // 以下是 FilePane 的角色
    required property int index  // 第几行
    required property string name  // 名字
    required property string kind  // dir / file / drive / desktop …
    required property string dateText  // 修改日期
    required property string typeText  // 类型
    required property string sizeText  // 大小
    required property bool selected  // 选了
    required property bool isFile  // 是文件，不能进去
    readonly property bool pickable: isFile || kind === "dir"

    height: Theme.sizeControlHeight
    radius: Theme.radiusControl
    color: selected ? Theme.selection : area.containsMouse ? Theme.field : "transparent"
    border.width: focused ? Theme.space1 / 2 : 0
    border.color: Theme.focus
    Accessible.role: Accessible.ListItem
    Accessible.name: [name, typeText, sizeText, dateText].filter(t => t).join("，")
    Accessible.selected: selected
    Accessible.onPressAction: pickable ? root.pane.toggle(index) : root.pane.activate(index)

    /// 一格灰字
    component Cell: Text {
        height: root.height
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        color: root.selected ? Theme.selectionSub : Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }

    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onPressed: m => {
            root.ListView.view.currentIndex = root.index
            root.ListView.view.forceActiveFocus()
            if (m.modifiers & Qt.ControlModifier) root.pane.toggle(root.index)
            else root.pane.pick(root.index, (m.modifiers & Qt.ShiftModifier) !== 0)
        }
        onDoubleClicked: root.pane.activate(root.index)
    }

    Row {
        x: Theme.space2
        width: parent.width - Theme.space2 * 2

        Item {
            width: Theme.sizeFileCheck
            height: root.height
            Rectangle {
                visible: root.pickable
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.sizeCheckbox
                height: width
                radius: Theme.space1
                color: "transparent"
                border.width: 1
                border.color: root.selected ? Theme.textOnAccent : Theme.text3
                OdIcon {
                    visible: root.selected
                    anchors.centerIn: parent
                    width: parent.width - Theme.space1
                    height: width
                    strokeWidth: 2
                    color: Theme.textOnAccent
                    path: Icons.check
                }
            }
            MouseArea {  // 方框周围也算，不用点得很准
                enabled: root.pickable
                anchors.fill: parent
                onClicked: root.pane.toggle(root.index)
            }
        }
        Item {
            width: parent.width - Theme.sizeFileCheck - Theme.sizeFileDate - Theme.sizeFileSize - (root.showType ? Theme.sizeFileType : 0)
            height: root.height
            OdIcon {
                id: glyph
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.sizeNavIcon
                height: width
                path: root.isFile ? Icons.file : root.kind === "drive" ? Icons.drive : root.kind === "desktop" ? Icons.display
                      : root.kind === "downloads" ? Icons.download : Icons.folder
                color: root.selected ? Theme.textOnAccent : root.isFile ? Theme.text2 : Theme.navIcon
            }
            Cell {
                anchors.left: glyph.right
                anchors.leftMargin: Theme.space2
                anchors.right: parent.right
                anchors.rightMargin: Theme.space2
                text: root.name
                elide: Text.ElideMiddle  // 扩展名在后面，要看得见
                ToolTip.visible: truncated && area.containsMouse
                ToolTip.delay: Theme.durationSelect
                ToolTip.text: text
                color: root.selected ? Theme.textOnAccent : Theme.text1
            }
        }
        Cell { width: Theme.sizeFileDate; text: root.dateText }
        Cell { visible: root.showType; width: Theme.sizeFileType; text: root.typeText; rightPadding: Theme.space2 }
        Cell { width: Theme.sizeFileSize; text: root.sizeText }
    }
}
