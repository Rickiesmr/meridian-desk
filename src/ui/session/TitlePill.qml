// 串流窗口标题栏上的「控制中心」按钮（R-046）：用户 2026-12-26：“改成做在远程控制页里，类似于 uu 远程”。
// 一个小窗贴在系统按钮左边，位置由 StreamWindow（C++）摆，跟着串流窗口动；这里只管画什么、多宽。
// 标题栏窄了先收掉连接状态，再窄只剩图标，不盖住系统按钮和能拖动的地方。
// 不接焦点：点它的时候键盘还归远程画面，菜单自己去拿。
import QtQuick
import QtQuick.Window
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Window {
    id: root

    /// 标题栏高度（StreamWindow）
    property int barHeight
    /// 标题栏里能用的宽度（StreamWindow）
    property int room
    /// 连接方式：direct / relay
    property string linkKind
    /// 延迟毫秒（直连时显示）
    property int latencyMs
    /// 正在重连（K-09）
    property bool reconnecting
    /// 菜单开着：按钮亮一档
    property bool open
    /// 还没传完的有几个：按钮上带个数
    property int transfers
    /// 鼠标在上面
    readonly property bool pointerOver: visible && hover.hovered
    /// 点了按钮
    signal clicked()

    transientParent: null
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.NoDropShadowWindowHint
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：主界面不在前台时工具窗口默认会藏起来
    title: qsTr("控制中心按钮")
    color: "transparent"
    width: row.implicitWidth
    height: pill.height

    HoverHandler { id: hover }

    Row {
        id: row
        spacing: Theme.space2

        OdStatus {
            anchors.verticalCenter: parent.verticalCenter
            visible: root.room >= implicitWidth + pill.wide + row.spacing && (root.reconnecting || root.linkKind !== "")
            onGlass: true
            still: true  // 贴在画面上的小窗一直重画，会和视频抢显卡
            kind: root.reconnecting ? "warn" : root.linkKind
            text: root.reconnecting ? qsTr("正在重连") : root.linkKind === "relay" ? qsTr("中继")
                  : root.latencyMs > 0 ? qsTr("直连 %1 毫秒").arg(root.latencyMs) : qsTr("直连")
        }

        Rectangle {
            id: pill
            /// 带文字时多宽
            readonly property real wide: label.implicitWidth + icon.width + Theme.space1 + Theme.space3 * 2
            readonly property bool compact: root.room < wide
            height: Math.min(root.barHeight, Math.max(Theme.sizeStepDot, Math.min(root.barHeight - Theme.space2, Theme.sizeControlHeight)))
            width: compact ? height * 1.5 : wide
            radius: height / 2
            color: Theme.accent
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("控制中心")
            Accessible.onPressAction: root.clicked()

            Rectangle {  // 指着、开着时亮一档
                anchors.fill: parent
                radius: parent.radius
                visible: hover.hovered || root.open
                color: Theme.streamButton
            }
            OdIcon {
                id: icon
                path: Icons.menu
                color: Theme.streamText
                width: Theme.sizeChevron
                height: width
                anchors.verticalCenter: parent.verticalCenter
                x: pill.compact ? (pill.width - width) / 2 : Theme.space3
            }
            Text {
                id: label
                visible: !pill.compact
                anchors.verticalCenter: parent.verticalCenter
                x: icon.x + icon.width + Theme.space1
                text: root.transfers > 0 ? qsTr("控制中心　%1 个在传").arg(root.transfers) : qsTr("控制中心")
                color: Theme.streamText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                font.weight: Theme.weightSemibold
            }
            MouseArea {
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.clicked()
            }
        }
    }
}
