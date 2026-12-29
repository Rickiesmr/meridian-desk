// 串流窗口标题栏上的「控制中心」按钮（R-046）：用户 2026-12-26：“改成做在远程控制页里，类似于 uu 远程”；
// 2026-12-28：“感觉没有质感……要有深层的东西”。现在是一件整的东西：标题栏上刻一道槽，左边是连接状态，右边嵌一颗蓝色的键，
// 键上一颗玻璃球（品牌的子午线）。按下去键会沉。
// 一个小窗贴在系统按钮左边，位置由 StreamWindow（C++）摆，跟着串流窗口动；这里只管画什么、多宽。
// 标题栏窄了先收掉连接状态，再窄只剩玻璃球，不盖住系统按钮和能拖动的地方。不接焦点：点它的时候键盘还归远程画面。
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
    /// 菜单开着：键沉下去，箭头朝上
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
    width: slot.width
    height: slot.height + 1  // 多一行给槽的下沿亮边

    HoverHandler { id: hover }

    OdGroove {
        id: slot
        /// 槽和键之间的缝
        readonly property int gap: Theme.space1 / 2
        /// 上下各留多少：贴着标题栏的上下边就挤（用户 2026-12-29：“这里太贴了，不够好看”）
        readonly property int air: Theme.space1
        width: status.space + pill.width + gap * 2
        height: Math.min(root.barHeight - 2, Math.max(Theme.space5, Math.min(root.barHeight - air * 2, Theme.space6)))
        radius: height / 2
        // 不透明的颜色：标题栏固定是白的（2026-12-27 用户定），深色模式也一样
        topColor: Theme.streamGrooveTop
        bottomColor: Theme.streamGrooveBottom
        lipColor: Theme.streamTitle

        OdStatus {
            id: status
            /// 占多宽，收掉时是 0
            readonly property real space: visible ? implicitWidth + Theme.space2 : 0
            x: Theme.space1
            anchors.verticalCenter: parent.verticalCenter
            visible: root.room >= implicitWidth + pill.wide + Theme.space3 && (root.reconnecting || root.linkKind !== "")
            onTitle: true
            still: true  // 贴在画面上的小窗一直重画，会和视频抢显卡
            kind: root.reconnecting ? "warn" : root.linkKind
            text: root.reconnecting ? qsTr("正在重连") : root.linkKind === "linking" ? qsTr("正在建立直连")
                  : root.linkKind === "relay" ? qsTr("中继")
                  : root.latencyMs > 0 ? qsTr("直连 %1 毫秒").arg(root.latencyMs) : qsTr("直连")
        }

        OdSurface {
            id: pill
            /// 带文字时多宽
            readonly property real wide: label.x + label.implicitWidth + arrow.width + Theme.space1 + Theme.space3
            readonly property bool compact: root.room < wide + slot.gap * 2
            readonly property bool down: root.open || area.pressed
            x: parent.width - width - slot.gap
            y: slot.gap
            height: parent.height - slot.gap * 2
            width: compact ? height * 1.5 : wide
            radius: height / 2
            lift: down ? 0 : 2
            topColor: down ? Theme.accentBottom : Theme.accentTop
            bottomColor: down ? Theme.accentTop : Theme.accentBottom
            edgeColor: Theme.accentEdge
            sheenColor: down ? "transparent" : Theme.glassSheen
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("控制中心")
            Accessible.onPressAction: root.clicked()

            Rectangle {  // 指着时亮一档
                anchors.fill: parent
                radius: parent.radius
                visible: hover.hovered && !pill.down
                color: Theme.streamButton
            }
            OdArt {
                id: gem
                name: "gem"
                width: Theme.sizeNavIcon
                height: width
                anchors.verticalCenter: parent.verticalCenter
                x: pill.compact ? (pill.width - width) / 2 : Theme.space1
            }
            Text {
                id: label
                visible: !pill.compact
                anchors.verticalCenter: parent.verticalCenter
                x: gem.width + Theme.space1 * 2 + Theme.space1 / 2
                text: root.transfers > 0 ? qsTr("控制中心　%1 个在传").arg(root.transfers) : qsTr("控制中心")
                color: Theme.streamText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                font.weight: Theme.weightSemibold
            }
            OdIcon {  // 朝下的箭头：点开是往下展的菜单
                id: arrow
                visible: !pill.compact
                path: Icons.chevron
                viewSize: Theme.sizeChevron
                width: Theme.sizeChevron * 0.7
                height: width
                strokeWidth: 2
                color: Theme.streamText
                rotation: root.open ? -90 : 90
                anchors.verticalCenter: parent.verticalCenter
                anchors.verticalCenterOffset: root.open ? 0 : 1  // 图标在格子里偏了一点，转过来就偏上
                x: label.x + label.implicitWidth + Theme.space1 + Theme.space1 / 2
            }
            MouseArea {
                id: area
                anchors.fill: parent
                cursorShape: Qt.PointingHandCursor
                onClicked: root.clicked()
            }
        }
    }
}
