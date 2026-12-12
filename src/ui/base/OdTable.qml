// 设计系统基础组件：只读表格（原型 table.hist：灰色小号表头、每行下面一条细线、最后一行不画线）。
// 第一处用在分享管理页的“最近谁连过”（K-06，R-006 第 5 条；设计系统样张 OdTable）。放在 OdGroupCard 里，左右已留边。
// 列宽按 widths 的比例分；格子里的字太长时省略号截断，不换行（一行一条记录，好扫读）。
import QtQuick
import meridiandesk.theme

Column {
    id: table

    /// 表头文字
    property var headers: []
    /// 各列宽度比例（和 headers 一样长），如 [3, 2, 3, 2, 2]
    property var widths: []
    /// 行：每行是和 headers 一样长的字符串数组
    property var rows: []

    readonly property real totalWeight: widths.reduce((a, b) => a + b, 0)

    function columnWidth(i) {
        return table.width * table.widths[i] / table.totalWeight
    }

    width: parent.width
    Accessible.role: Accessible.Table

    Row {
        Repeater {
            model: table.headers
            delegate: Text {
                /// 第几列
                required property int index
                /// 表头文字
                required property string modelData
                width: table.columnWidth(index)
                topPadding: Theme.space2
                bottomPadding: Theme.space2
                rightPadding: Theme.space2
                text: modelData
                elide: Text.ElideRight
                color: Theme.text3
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
                font.weight: Theme.weightSemibold
                Accessible.role: Accessible.ColumnHeader
            }
        }
    }

    Repeater {
        model: table.rows
        delegate: Item {
            id: line
            /// 第几行
            required property int index
            /// 这一行的格子
            required property var modelData
            width: table.width
            height: cells.implicitHeight
            Accessible.role: Accessible.Row

            Rectangle {  // 行上面的细线（表头下面那条也是它）
                width: parent.width
                height: 1
                color: Theme.hairline
            }
            Row {
                id: cells
                Repeater {
                    model: line.modelData
                    delegate: Text {
                        /// 第几列
                        required property int index
                        /// 格子里的字
                        required property string modelData
                        width: table.columnWidth(index)
                        topPadding: Theme.space2 + 1
                        bottomPadding: Theme.space2 + 1
                        rightPadding: Theme.space2
                        text: modelData
                        elide: Text.ElideRight
                        color: Theme.text1
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontFootnote
                        Accessible.role: Accessible.Cell
                        Accessible.name: modelData
                    }
                }
            }
        }
    }
}
