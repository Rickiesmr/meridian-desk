// 控制中心（R-046）：标题栏「控制中心」或全屏工具条点开的菜单。右边一列是各项，点带箭头的在左边展开一张卡片
// （画质、显示器）。只放真的能用的：对方只有一块屏幕时没有“切换下一个屏幕”，用连接码连的没有“文件传输”。
// 点菜单外面、按 Esc 就收起。小窗自己一直是展开后的大小，露出来的只有两张卡片：开关下一级时不用挪窗口，不会闪。
import QtQuick
import QtQuick.Window
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Window {
    id: root

    /// SessionModel；测试里是同样属性的替身
    property var session
    /// 还没传完的文件数：断开前多问一次
    property int transfers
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

    /// 在屏幕上这个点的左下方展开：right 是菜单右边，top 是上边（逻辑坐标）
    function openAt(right, top, area) {
        root.screen = area
        x = Math.max(area.virtualX, Math.min(right, area.virtualX + area.width) - width)
        y = Math.max(area.virtualY, Math.min(top, area.virtualY + area.height - height))
        panel = ""
        stop.sure = false
        visible = true
        raise()
        requestActivate()
        settling.restart()
        away.restart()
    }
    /// 全屏工具条上直接点了“断开”、还有文件没传完：打开菜单，停在“仍要断开”那一问上
    function askStop(right, top, area) { openAt(right, top, area); stop.sure = true }
    function close() { visible = false }

    transientParent: null
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.NoDropShadowWindowHint
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：主界面不在前台时工具窗口默认会藏起来
    title: qsTr("控制中心")
    color: "transparent"
    width: main.width + side.width + Theme.space2
    height: Math.max(main.height, side.height)
    // 刚弹出时激活会来回跳一下（实测给了又收，1 毫秒内），当成“点了别处”的话菜单一闪就没了；真没拿到激活的由 away 收
    onActiveChanged: if (!active && !settling.running) close()

    HoverHandler {
        id: hover
        onHoveredChanged: if (!hovered) away.restart()
    }
    MouseArea { anchors.fill: parent; onPressed: root.close() }  // 小窗里没画东西的地方，看着就是菜单外面
    Shortcut { sequence: "Esc"; onActivated: root.panel !== "" ? root.panel = "" : root.close() }
    Timer { id: settling; interval: Theme.durationSlow }
    Timer {  // 系统没给激活时等不到“失去激活”，改成鼠标离开一会儿就收
        id: away
        interval: Theme.durationSlow * 2
        onTriggered: if (!root.active && !hover.hovered) root.close()
    }

    MenuCard {
        id: side
        width: Theme.sizeInspector
        height: (root.panel === "display" ? display.implicitHeight : quality.implicitHeight) + Theme.space4 * 2
        visible: root.panel !== ""

        QualityPanel {
            id: quality
            visible: root.panel === "quality"
            anchors.fill: parent
            anchors.margins: Theme.space4
            quality: root.session ? root.session.quality : ({})
            liveBitrateKbps: root.session ? root.session.liveBitrateKbps : 0
            nativeRes: root.current.width > 0 ? root.current.width + "x" + root.current.height : ""
            onApplied: (w, h, fps, kbps) => {
                root.close()
                root.session.changeQuality(w, h, fps, kbps)
            }
        }
        DisplayMenu {
            id: display
            visible: root.panel === "display"
            anchors.fill: parent
            anchors.margins: Theme.space4
            displays: root.displays
            currentDisplay: root.session ? root.session.currentDisplay : 0
            scaleBusy: root.session ? root.session.scaleBusy : false
            onPicked: index => {
                root.close()
                root.session.switchDisplay(index)
            }
            onScalePicked: step => root.session.setDisplayScale(root.current.index, step)  // 不收：要看着新的一档打上勾
        }
    }

    MenuCard {
        id: main
        anchors.right: parent.right
        width: Theme.sizeSidebar + Theme.space5
        height: list.implicitHeight + Theme.space2 * 2

        Column {
            id: list
            x: Theme.space2
            y: Theme.space2
            width: parent.width - Theme.space2 * 2

            Column {
                leftPadding: Theme.space3
                rightPadding: Theme.space3
                topPadding: Theme.space1
                bottomPadding: Theme.space2
                spacing: Theme.space1 / 2
                Text {
                    width: list.width - Theme.space3 * 2
                    text: root.session ? root.session.deviceName : ""
                    elide: Text.ElideRight
                    color: Theme.streamText
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                    font.weight: Theme.weightSemibold
                }
                Text {
                    text: qsTr("剪贴板同步中")
                    color: Theme.streamText
                    opacity: 0.65
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontCaption
                }
            }
            MenuRow {
                visible: root.displays.length > 1
                icon: Icons.nextDisplay
                text: qsTr("切换下一个屏幕")
                onClicked: { root.close(); root.session.switchDisplay(root.nextIndex) }
            }
            MenuRow {
                icon: Icons.quality
                text: qsTr("画质")
                more: true
                open: root.panel === "quality"
                onClicked: root.panel = open ? "" : "quality"
            }
            MenuRow {
                visible: root.displays.length > 1 || (root.current.scaleSteps || []).length > 1
                icon: Icons.display
                text: qsTr("显示器")
                note: root.displays.length > 1 ? root.current.name || "" : ""
                more: true
                open: root.panel === "display"
                onClicked: root.panel = open ? "" : "display"
            }
            MenuRow {
                visible: !!root.session && !root.session.direct
                icon: Icons.transfer
                text: qsTr("文件传输")
                note: root.transfers > 0 ? qsTr("%1 个在传").arg(root.transfers) : ""
                onClicked: { root.close(); root.filesRequested() }
            }
            MenuRow {
                icon: Icons.minimize
                text: qsTr("最小化")
                onClicked: { root.close(); root.session.minimizeStream() }
            }
            MenuRow {
                readonly property bool windowed: root.session ? root.session.windowed : true
                icon: windowed ? Icons.fullscreen : Icons.restore
                text: windowed ? qsTr("全屏") : qsTr("退出全屏")
                onClicked: { root.close(); root.session.toggleWindowed() }
            }
            MenuRow {
                id: stop
                /// 已经提醒过还有文件在传
                property bool sure
                icon: Icons.power
                stop: true
                text: sure ? qsTr("还有 %1 个没传完，仍要断开").arg(root.transfers) : qsTr("断开")
                onClicked: {
                    if (root.transfers > 0 && !sure) {
                        sure = true
                        return
                    }
                    root.close()
                    root.session.disconnect()
                }
            }
        }
    }
}
