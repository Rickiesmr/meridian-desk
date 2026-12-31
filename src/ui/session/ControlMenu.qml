// 控制中心（R-046）：标题栏「控制中心」或全屏工具条点开的菜单。右边一列是各项，点带箭头的在左边展开一张卡片
// （画质、显示器）。只放真的能用的：对方只有一块屏幕时没有“切换下一个屏幕”，用连接码连的没有“文件传输”。
// 2026-12-28 起头上画着正在控制的那台电脑（MenuHeader），各行分三组：画面和文件、窗口、断开。点菜单外面、按 Esc 就收起。小窗自己一直是展开后的大小，露出来的只有两张卡片：开关下一级时不用挪窗口，不会闪。
import QtQuick
import QtQuick.Window
import meridiandesk.theme

Window {
    id: root

    /// SessionModel；测试里是同样属性的替身
    property var session
    /// 还没传完的文件数：断开前多问一次
    property int transfers
    /// 正在控制几台：两台以上时多一行“断开全部”（specs/006 R-606）
    property int sessions: 1
    /// 其中有几台还在传文件：全断之前也多问一次
    property int sending
    /// 点了“断开”、也问过了：标签页里要先换到相邻的再断，所以能换掉
    property var stopNow: () => root.session.disconnect()
    /// 点了“断开全部”
    signal stopAllRequested()
    /// 点了“文件传输”
    signal filesRequested()

    /// 展开的下一级：""、"quality"、"display"
    property string panel: ""
    readonly property bool pointerOver: visible && hover.hovered  // 在鼠标底下收起时不一定收得到“离开”
    readonly property var displays: session ? session.displays : []
    readonly property var current: displays.find(d => session && d.index === session.currentDisplay) || ({})
    readonly property int nextIndex: {
        const i = displays.findIndex(d => d.index === root.current.index)
        return displays.length > 1 ? displays[(i + 1) % displays.length].index : 0
    }

    /// 小窗四周留给影子的宽度；窗口位置要把它让出去，菜单本身才对得齐按钮
    readonly property int margin: Theme.space6

    /// 在屏幕上这个点的左下方展开：right 是菜单右边，top 是上边（逻辑坐标）
    function openAt(right, top, area) {
        root.screen = area
        x = Math.max(area.virtualX - margin, Math.min(right, area.virtualX + area.width) - width + margin)
        y = Math.max(area.virtualY, Math.min(top, area.virtualY + area.height - height + margin * 2)) - margin
        panel = ""
        stop.sure = stop.sureAll = false
        visible = true
        raise()
        if (!reducedMotion) unfold.restart()
        requestActivate()
        settling.restart()
        away.restart()
    }
    /// 全屏工具条上直接点了“断开”、还有文件没传完：打开菜单，停在“仍要断开”那一问上
    function askStop(right, top, area) { openAt(right, top, area); stop.sure = true }
    function close() { visible = false }
    /// 点了带箭头的一行：开着就收，没开就开；刚因为指着它自动换过来的，这一点不算收
    function toggle(name) {
        panel = panel === name && !dwell.switched ? "" : name
        dwell.switched = false
    }
    /// 已经展开一张时，指着另一行就换成那一行的（停一下才换：斜着移进卡片会路过别的行）
    function aim(name, on) {
        if (on && panel !== "" && name !== panel) { dwell.name = name; dwell.restart() }
        else if (on || dwell.name === name) dwell.stop()  // 进新行可能先于离开旧行：离开的不是要换的那行就不管
    }

    transientParent: null
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.NoDropShadowWindowHint
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：主界面不在前台时工具窗口默认会藏起来
    title: qsTr("控制中心")
    color: "transparent"
    width: main.width + side.width + Theme.space2 + margin * 2
    height: Math.max(main.height, side.height) + margin * 2
    // 刚弹出时激活会来回跳一下（实测给了又收，1 毫秒内），当成“点了别处”的话菜单一闪就没了；真没拿到激活的由 away 收
    onActiveChanged: if (!active && !settling.running) close()

    HoverHandler {
        id: hover
        onHoveredChanged: if (!hovered) away.restart()
    }
    MouseArea { anchors.fill: parent; onPressed: root.close() }  // 小窗里没画东西的地方，看着就是菜单外面
    Shortcut { sequence: "Esc"; onActivated: root.panel !== "" ? root.panel = "" : root.close() }
    Timer {
        id: dwell
        /// 停够了换成哪一张
        property string name
        /// 现在这张是指着换过来的
        property bool switched
        interval: Theme.durationFast; onTriggered: { root.panel = name; switched = true }
    }
    Timer { id: settling; interval: Theme.durationSlow }
    Timer {  // 系统没给激活时等不到“失去激活”，改成鼠标离开一会儿就收
        id: away
        interval: Theme.durationSlow * 2
        onTriggered: if (!root.active && !hover.hovered) root.close()
    }

    NumberAnimation {  // 从按钮下面长出来
        id: unfold
        target: main
        property: "scale"
        from: 0.94; to: 1
        duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve
    }

    MenuPanel {
        id: side
        /// 展开的那一行：卡片的上边和它对齐，尖角指着它；下面放不下时往上挪，到菜单底边为止，窗口不用变大
        readonly property Item row: root.panel === "display" ? displayRow : qualityRow
        readonly property real rowTop: main.y + list.y + row.y
        x: root.margin; y: Math.max(root.margin, Math.min(rowTop, main.y + main.height - height))
        pointerY: rowTop + row.height / 2 - y
        visible: root.panel !== ""
        panel: root.panel
        session: root.session
        displays: root.displays
        current: root.current
        onCloseRequested: root.close()
    }

    MenuCard {
        id: main
        x: side.x + side.width + Theme.space2
        y: root.margin
        transformOrigin: Item.TopRight
        width: Theme.sizeMenu
        height: list.implicitHeight + Theme.space2 * 2

        Column {
            id: list
            x: Theme.space2
            y: Theme.space2
            width: parent.width - Theme.space2 * 2

            MenuHeader {
                width: parent.width
                deviceName: root.session ? root.session.deviceName : ""
                formFactor: root.session ? root.session.formFactor : ""
                linkKind: root.session ? root.session.linkKind : ""
                latencyMs: root.session ? root.session.latencyMs : 0
            }
            Item { width: 1; height: Theme.space2 }
            MenuRow {
                visible: root.displays.length > 1
                icon: "nextDisplay"
                text: qsTr("切换下一个屏幕")
                onClicked: { root.close(); root.session.switchDisplay(root.nextIndex) }
            }
            MenuRow {
                id: qualityRow
                icon: "quality"
                text: qsTr("画质")
                more: true
                open: root.panel === "quality"
                onClicked: root.toggle("quality")
                onHoveredChanged: root.aim("quality", hovered)
            }
            MenuRow {
                id: displayRow
                visible: root.displays.length > 1 || (root.current.scaleSteps || []).length > 1
                icon: "display"
                text: qsTr("显示器")
                note: root.displays.length > 1 ? root.current.name || "" : ""
                more: true
                open: root.panel === "display"
                onClicked: root.toggle("display")
                onHoveredChanged: root.aim("display", hovered)
            }
            MenuRow {
                visible: !!root.session && !root.session.direct
                icon: "transfer"
                text: qsTr("文件传输")
                note: root.transfers > 0 ? qsTr("%1 个在传").arg(root.transfers) : ""
                onClicked: { root.close(); root.filesRequested() }
            }
            MenuRule {}
            MenuRow {
                icon: "minimize"
                text: qsTr("最小化")
                onClicked: { root.close(); root.session.minimizeStream() }
            }
            MenuRow {
                readonly property bool windowed: root.session ? root.session.windowed : true
                icon: windowed ? "fullscreen" : "restore"
                text: windowed ? qsTr("全屏") : qsTr("退出全屏")
                onClicked: { root.close(); root.session.toggleWindowed() }
            }
            MenuRule {}
            StopRows {
                id: stop
                width: parent.width
                transfers: root.transfers
                sessions: root.sessions
                sending: root.sending
                onStopRequested: { root.close(); root.stopNow() }
                onStopAllRequested: { root.close(); root.stopAllRequested() }
            }
        }
    }
}
