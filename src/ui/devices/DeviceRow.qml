// 设备列表的一行（design.md 3b DeviceRow；R-002 看到设备、R-004 状态标签）：名字、系统、状态胶囊、连接按钮。
// K-01 先把“连接”放在行上；检查器 DeviceInspector（中继原因、更多操作）随后续切片补。
import QtQuick
import onedesk.theme
import "../base"

Rectangle {
    id: root

    /// 设备显示名
    property string name
    /// 系统和型号（“macOS 15 · MacBook Pro”）
    property string osDisplay
    /// 状态文字
    property string statusText
    /// 状态颜色类别（OdStatus.kind）
    property string statusKind: "neutral"
    /// 能不能点连接
    property bool canConnect: false
    /// 这一行是本机（不显示连接按钮）
    property bool isSelf: false
    /// 正在连这一台（按钮转为“请稍候…”）
    property bool connecting: false
    /// 点了“连接”
    signal connectRequested()

    implicitHeight: Theme.sizeRowHeight
    radius: Theme.radiusRow
    color: hover.hovered ? Theme.sidebarSelection : "transparent"

    HoverHandler { id: hover }

    Column {
        anchors.left: parent.left
        anchors.leftMargin: Theme.space4
        anchors.right: status.left
        anchors.rightMargin: Theme.space3
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.space1 / 2

        Text {
            width: parent.width
            text: root.isSelf ? qsTr("%1（本机）").arg(root.name) : root.name
            color: Theme.text1
            elide: Text.ElideRight
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCallout
            font.weight: Theme.weightSemibold
        }
        Text {
            width: parent.width
            text: root.osDisplay
            color: Theme.text3
            elide: Text.ElideRight
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
    }

    OdStatus {
        id: status
        text: root.statusText
        kind: root.statusKind
        anchors.right: connect.visible ? connect.left : parent.right
        anchors.rightMargin: Theme.space4
        anchors.verticalCenter: parent.verticalCenter
    }

    OdButton {
        id: connect
        visible: !root.isSelf
        text: qsTr("连接")
        kind: "primary"
        enabled: root.canConnect
        loading: root.connecting
        anchors.right: parent.right
        anchors.rightMargin: Theme.space4
        anchors.verticalCenter: parent.verticalCenter
        onClicked: root.connectRequested()
    }
}
