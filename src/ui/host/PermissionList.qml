// 「允许被控」要的系统权限清单（design.md 3b PermissionList；R-003）：每项显示“已授权”或“去授权”按钮。
// 本机设置和首次向导共用。授权后不用重启软件：HostModel 每 2 秒重读，这里跟着变。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Column {
    id: root

    /// HostModel.permissions：[{name, granted}]
    property var items: []
    /// 点了某项的“去授权”
    signal grantRequested(string name)

    /// 每项权限是干什么用的（原型「本机设置」的说明文字）
    readonly property var why: ({
        "屏幕录制": qsTr("让别人看到这台 Mac 的画面"),
        "辅助功能": qsTr("让别人用键盘鼠标操作这台 Mac"),
        "防火墙": qsTr("让组网里的电脑连得进来（只放行组网地址）")
    })

    spacing: Theme.space1

    Repeater {
        model: root.items

        delegate: Item {
            id: row
            /// 这一项权限：{name, granted}
            required property var modelData
            width: root.width
            height: Theme.sizeRowHeight

            Rectangle {  // 图标块：授权了绿勾，没授权橙色感叹号（原型 .li .ic）
                id: tile
                width: Theme.sizeTileIcon
                height: width
                radius: Theme.radiusControl - 1
                color: row.modelData.granted ? Theme.tileGreen : Theme.tileOrange
                anchors.left: parent.left
                anchors.verticalCenter: parent.verticalCenter
                OdIcon {
                    anchors.centerIn: parent
                    width: Theme.sizeNavIcon
                    height: width
                    strokeWidth: 1.8
                    color: Theme.textOnAccent
                    path: row.modelData.granted ? Icons.check : Icons.alert
                }
            }

            Column {
                anchors.left: tile.right
                anchors.leftMargin: Theme.space3
                anchors.right: action.left
                anchors.rightMargin: Theme.space3
                anchors.verticalCenter: parent.verticalCenter
                spacing: Theme.space1 / 2

                Text {
                    text: row.modelData.name
                    color: Theme.text1
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                }
                Text {
                    width: parent.width
                    text: root.why[row.modelData.name] || ""
                    color: Theme.text2
                    wrapMode: Text.Wrap
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontCaption
                }
            }

            Item {
                id: action
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(done.implicitWidth, button.implicitWidth)
                height: button.implicitHeight

                Text {
                    id: done
                    visible: row.modelData.granted
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("已授权")
                    color: Theme.green
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontFootnote
                    font.weight: Theme.weightSemibold
                }
                OdButton {
                    id: button
                    visible: !row.modelData.granted
                    anchors.right: parent.right
                    kind: "primary"
                    small: true
                    text: qsTr("去授权")
                    accessibleName: qsTr("去授权：") + row.modelData.name
                    onClicked: root.grantRequested(row.modelData.name)
                }
            }
        }
    }
}
