// 设备列表的一行（design.md 3b DeviceRow；R-002 看到设备、R-004 状态标签）：名字、系统、状态胶囊、连接按钮。
// 点行选中、右侧检查器显示详情（K-02）；离线的行变淡（design-system「设备列表行」）。
import QtQuick
import onedesk.theme
import "../base"

Rectangle {
    id: root

    /// 设备显示名
    property string name
    /// 第二行：系统，加上谁分享的、几天前在线
    property string subtitle
    /// 在线（离线的行变淡）
    property bool online: true
    /// 选中（右侧检查器显示的就是它）
    property bool selected: false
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
    /// 点了这一行
    signal selectRequested()

    implicitHeight: Theme.sizeRowHeight
    radius: Theme.radiusRow
    color: selected || hover.hovered ? Theme.sidebarSelection : "transparent"
    opacity: online || isSelf ? 1 : 0.6
    Accessible.role: Accessible.ListItem
    Accessible.name: name + "，" + statusText
    Accessible.selected: selected
    Accessible.onPressAction: root.selectRequested()

    HoverHandler { id: hover }
    TapHandler { onTapped: root.selectRequested() }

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
            text: root.subtitle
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
