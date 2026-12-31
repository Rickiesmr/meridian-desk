// 全屏时的串流工具条（design.md 3b StreamToolbar；R-007、R-046）：全屏没有标题栏，「控制中心」按钮没地方放，所以屏幕顶上
// 留一颗把手，鼠标移上去整条滑下来：连的是哪台、控制中心、最小化、退出全屏、断开。窗口模式下不出现（TitlePill 在标题栏上）。
// 平时收着只露把手；进全屏后先露 3 秒；菜单开着、正在重连时不收（用户 2026-12-11）。
// 按住条的空白处能左右拖（用户 2026-12-12）：只左右不上下，免得盖住画面中间；位置记在本机，下次还在那里。
import QtCore
import QtQuick
import QtQuick.Window
import meridiandesk.theme

Window {
    id: root

    /// 连的是哪台电脑
    property string deviceName
    /// 同 SessionTabs.tabs（specs/006）
    property var tabs: []
    /// 现在看着的是哪个标签
    property string currentId
    /// 点了某个标签
    signal activated(string id)
    /// 点了某个标签的关闭
    signal closeRequested(string id)
    /// 点了加号
    signal addRequested()
    /// 连接方式：direct / relay
    property string linkKind
    /// 延迟毫秒（直连时显示）
    property int latencyMs
    /// 正在重连（K-09）：状态写“正在重连”，工具条不收
    property bool reconnecting
    /// 控制中心的菜单开着：工具条不收
    property bool menuOpen
    /// 点了“控制中心”：菜单右边对齐到 right，上边在 top（屏幕逻辑坐标）
    signal menuRequested(real right, real top)
    /// 点了“退出全屏”
    signal windowToggleRequested()
    /// 点了“最小化”
    signal minimizeRequested()
    /// 点了“断开”
    signal disconnectRequested()

    /// 左右拖过的距离（离屏幕正中，像素）；超出屏幕的部分在 slide 里截掉，换到小一点的屏幕也不会跑出去
    property real offsetX: 0
    readonly property real slide: Math.max(-(Screen.width - width) / 2, Math.min((Screen.width - width) / 2, offsetX))

    Settings { category: "streamToolbar"; property alias offsetX: root.offsetX }  /// 拖过的位置记在本机

    /// 鼠标在工具条上：这时 Alt+Tab、Win 键留给本机，回到远程画面上才发给被控电脑（R-043）
    readonly property bool pointerOver: visible && hover.hovered
    /// 整条该露出来
    readonly property bool shown: menuOpen || reconnecting || hover.hovered || linger.running || peek.running
    /// 露出的程度：0 只剩把手，1 整条在屏幕上；动画里小窗保持大尺寸，收完才缩成把手大小
    property real reveal: shown ? 1 : 0
    Behavior on reveal {
        enabled: !reducedMotion
        NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
    }

    title: qsTr("%1 的串流工具条").arg(deviceName)
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowDoesNotAcceptFocus
    transientParent: null
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：主界面不在前台时工具窗口默认会藏起来
    color: "transparent"
    width: reveal > 0 ? bar.width : Theme.sizeSidebar
    height: reveal > 0 ? bar.height + Theme.space2 * 2 : Theme.space3
    x: Screen.virtualX + (Screen.width - width) / 2 + slide
    y: Screen.virtualY
    onVisibleChanged: if (visible) peek.restart()

    HoverHandler {
        id: hover
        onHoveredChanged: if (!hovered) linger.restart()
    }

    ToolbarHandle {  // 收起时屏幕顶上的把手
        anchors.horizontalCenter: parent.horizontalCenter
        opacity: 1 - root.reveal
    }

    StreamBar {
        id: bar
        anchors.horizontalCenter: parent.horizontalCenter
        y: Theme.space2 - (1 - root.reveal) * (height + Theme.space3)
        opacity: root.reveal
        deviceName: root.deviceName
        tabs: root.tabs
        currentId: root.currentId
        room: root.Screen.width
        onActivated: id => root.activated(id)
        onCloseRequested: id => root.closeRequested(id)
        onAddRequested: root.addRequested()
        linkKind: root.linkKind
        latencyMs: root.latencyMs
        reconnecting: root.reconnecting
        revealed: root.reveal > 0
        onMenuClicked: right => root.menuRequested(root.x + bar.x + right, root.y + bar.y + bar.height + Theme.space2)
        onWindowClicked: root.windowToggleRequested()
        onMinimizeClicked: root.minimizeRequested()
        onDisconnectClicked: root.disconnectRequested()
        // 先截到屏幕内再加：一直往外拖时 offsetX 不会越攒越大，往回拖立刻就动
        onDragged: dx => root.offsetX = root.slide + dx
    }

    Timer {  // 鼠标移开后再留一会儿，免得擦边就收
        id: linger
        interval: Theme.durationSlow
    }
    Timer {  // 刚进全屏先露 3 秒
        id: peek
        interval: Theme.durationSlow * 4
    }
}
