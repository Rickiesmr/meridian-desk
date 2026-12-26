// 文件列表的表头（R-047）：全选、名称、修改日期、类型、大小。点一列按它排，再点一次倒过来。
import QtQuick
import meridiandesk.theme
import "../base"

Item {
    id: root

    /// FilePane：排序和全选
    property var pane
    /// 窄的时候不列“类型”
    property bool showType: true

    implicitHeight: Theme.sizeControlHeight

    /// 一列的名字；排着的那列带箭头
    component Column: Item {
        /// 列名
        property string title
        /// FilePane.sortBy 认的名字
        property string key
        readonly property bool current: root.pane && root.pane.sortKey === key
        height: root.height
        Accessible.role: Accessible.ColumnHeader
        Accessible.name: title
        Accessible.onPressAction: root.pane.sortBy(key)
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            text: parent.current ? parent.title + (root.pane.ascending ? " ↑" : " ↓") : parent.title
            elide: Text.ElideRight
            color: parent.current ? Theme.text1 : Theme.text3
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
            font.weight: Theme.weightSemibold
        }
        MouseArea {
            anchors.fill: parent
            onClicked: root.pane.sortBy(parent.key)
        }
    }

    Row {
        x: Theme.space2
        width: parent.width - Theme.space2 * 2

        Item {
            width: Theme.sizeFileCheck
            height: root.height
            OdCheckbox {
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.sizeCheckbox
                enabled: !!root.pane && root.pane.count > 0 && root.pane.path !== ""
                opacity: enabled ? 1 : 0.35
                Accessible.name: qsTr("全选")
                onCheckedChanged: if (checked !== all.value) root.pane.selectAll(checked)
                // 勾选框点了会改自己的 checked，绑定会断；用 Binding 随时拉回真实状态
                Binding on checked { value: all.value }
                QtObject {
                    id: all
                    /// 这个文件夹里的全选了
                    readonly property bool value: !!root.pane && root.pane.count > 0 && root.pane.selectedCount === root.pane.count
                }
            }
        }
        Column {
            title: qsTr("名称")
            key: "name"
            width: parent.width - Theme.sizeFileCheck - Theme.sizeFileDate - Theme.sizeFileSize - (root.showType ? Theme.sizeFileType : 0)
        }
        Column { title: qsTr("修改日期"); key: "date"; width: Theme.sizeFileDate }
        Column { visible: root.showType; title: qsTr("类型"); key: "type"; width: Theme.sizeFileType }
        Column { title: qsTr("大小"); key: "size"; width: Theme.sizeFileSize }
    }

    Rectangle {
        anchors.bottom: parent.bottom
        width: parent.width
        height: 1
        color: Theme.hairline
    }
}
