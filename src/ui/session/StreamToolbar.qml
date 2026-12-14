// 串流工具条（design.md 3b StreamToolbar；R-007、D-13，K-04；原型串流窗口顶栏）：浮在屏幕顶部中间的置顶小窗（SDL 串流窗口里
// 没有 Qt 控件和读屏），条本身在 StreamBar，面板在小窗里往下展开。用户 2026-12-11：平时收到顶上只露一颗把手，鼠标移上去
// 整条滑下来、移开一会儿收回（开流后先露 3 秒；有面板、重连、提示时不收）；面板展开后点到别处（小窗失去激活）就收回。
// 文件传输面板（R-035）例外：只有点「收起」、再点一次工具条按钮或按 Esc 才收。用户 2026-12-14 晚（Mac 控制 Mac 试 0.1.47）
// 定的：点远程画面、去访达或资源管理器复制文件、鼠标移开都不收，回来能直接粘贴或拖进去（推翻了 12-11“点别处就收”）。
// 拖着文件经过工具条（收着时就是顶上的把手）会自动展开它，松手后拿回激活，方便接着按 Ctrl+V / Command+V。
// 画质、显示器面板开着小窗却没拿到激活时（系统不让抢前台），没有“失去激活”可等，改成鼠标离开工具条一会儿就收。
// 按住条的空白处能左右拖（用户 2026-12-12，Win 和 Mac 都要）：只左右不上下，免得盖住画面中间；位置记在本机，下次连接还在那里。
import QtCore
import QtQuick
import QtQuick.Window
import meridiandesk.theme
import "../base"

Window {
    id: root

    /// 连的是哪台电脑
    property string deviceName
    /// 连接方式：direct / relay
    property string linkKind
    /// 延迟毫秒（直连时显示）
    property int latencyMs
    /// 正在重连（K-09）：状态写“正在重连”，工具条不收
    property bool reconnecting
    /// 那台电脑的显示器：[{ index, name, primary, width, height }]；只有一块时不显示菜单
    property var displays: []
    /// 正在推的显示器编号
    property int currentDisplay
    /// 这次连接的画质：{ width, height, fps, bitrateKbps }
    property var quality: ({})
    /// 串流窗口现在是普通窗口（SessionModel.windowed）
    property bool windowed
    /// FileShelf（SessionModel.shelf）：文件传输面板放上去的文件
    property var shelf
    /// 用连接码连的（R-036）：不能传文件，没有“文件传输”
    property bool direct
    /// 点了“按新画质重新连接”
    signal qualityRequested(int width, int height, int fps, int bitrateKbps)
    /// 在显示器菜单里选了另一块
    signal displaySwitchRequested(int index)
    /// 点了“窗口 / 全屏”
    signal windowToggleRequested()
    /// 点了“最小化”
    signal minimizeRequested()
    /// 点了“断开”
    signal disconnectRequested()

    /// 在工具条下方短暂显示一句话（切到了哪块、剪贴板只同步了前 1 MB）
    function showNotice(text) {
        notice.text = text
        noticeTimer.restart()
    }

    /// 左右拖过的距离（离屏幕正中，像素）；超出屏幕的部分在 slide 里截掉，换到小一点的屏幕也不会跑出去
    property real offsetX: 0
    readonly property real slide: Math.max(-(Screen.width - width) / 2, Math.min((Screen.width - width) / 2, offsetX))

    Settings { category: "streamToolbar"; property alias offsetX: root.offsetX }  /// 拖过的位置记在本机

    /// 鼠标在工具条（含展开的面板）上：这时 Alt+Tab、Win 键留给本机，回到远程画面上才发给被控电脑（R-043）
    readonly property bool pointerOver: hover.hovered
    /// 展开着的面板：""、"quality"、"display"、"files"
    property string panel: ""
    readonly property var current: displays.find(d => d.index === currentDisplay) || ({})
    /// 整条该露出来
    readonly property bool shown: panel !== "" || panels.visible || reconnecting || noticeTimer.running || hover.hovered || linger.running || peek.running
    /// 露出的程度：0 只剩把手，1 整条在屏幕上；动画里小窗保持大尺寸，收完才缩成把手大小
    property real reveal: shown ? 1 : 0
    Behavior on reveal {
        enabled: !reducedMotion
        NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
    }

    title: qsTr("%1 的串流工具条").arg(deviceName)
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    transientParent: null  // 不挂在主窗口下：挂着时主窗口激活也算它激活（QWindow::isActive），点回主窗口面板收不回
    color: "transparent"
    width: reveal > 0 ? Math.max(bar.width, panels.visible ? Theme.sizeInspector : 0) : Theme.sizeSidebar
    height: reveal > 0 ? column.implicitHeight + Theme.space2 : Theme.space3
    x: Screen.virtualX + (Screen.width - width) / 2 + slide
    y: Screen.virtualY
    onVisibleChanged: { panel = ""; if (visible) peek.restart() }
    // 面板一打开就拿激活（读屏、键盘打开时窗口本来没激活），点到串流画面或别的窗口时 active 变 false，面板收回
    onPanelChanged: if (panel !== "") { requestActivate(); away.restart() }  // 画质、显示器：激活被拒、鼠标又不在上面时也收得回
    onActiveChanged: if (!active && panel !== "files") panel = ""

    HoverHandler {
        id: hover
        onHoveredChanged: if (!hovered) { linger.restart(); away.restart() }
    }
    DropArea {  // 拖着文件经过工具条：展开文件传输面板，松手就放上去（R-035）
        anchors.fill: parent
        enabled: !root.direct
        onEntered: d => {
            root.panel = "files"
            d.accepted = d.hasUrls
        }
        onDropped: d => {
            root.shelf.add(d.urls)
            d.acceptProposedAction()
            root.requestActivate()  // 拖放时系统不让它激活：松手后拿回来，接着按粘贴键就进面板
        }
    }

    ToolbarHandle {  // 收起时屏幕顶上的把手
        anchors.horizontalCenter: parent.horizontalCenter
        opacity: 1 - root.reveal
    }

    Column {
        id: column
        width: parent.width
        y: Theme.space2 - (1 - root.reveal) * (bar.height + Theme.space3)
        opacity: root.reveal
        spacing: Theme.space2

        StreamBar {
            id: bar
            anchors.horizontalCenter: parent.horizontalCenter
            deviceName: root.deviceName
            linkKind: root.linkKind
            latencyMs: root.latencyMs
            reconnecting: root.reconnecting
            displayName: root.displays.length > 1 ? (root.current.name || qsTr("显示器")) : ""
            windowed: root.windowed
            onQualityClicked: root.panel = root.panel === "quality" ? "" : "quality"
            onDisplayClicked: root.panel = root.panel === "display" ? "" : "display"
            fileCount: root.shelf ? root.shelf.files.length : 0
            files: !root.direct
            onFilesClicked: root.panel = root.panel === "files" ? "" : "files"
            onWindowClicked: root.windowToggleRequested()
            onMinimizeClicked: {
                root.panel = ""
                root.minimizeRequested()
            }
            onDisconnectClicked: root.disconnectRequested()
            // 先截到屏幕内再加：一直往外拖时 offsetX 不会越攒越大，往回拖立刻就动
            onDragged: dx => root.offsetX = root.slide + dx
        }

        ToolbarPanels {
            id: panels
            anchors.horizontalCenter: parent.horizontalCenter
            want: root.panel
            quality: root.quality
            displays: root.displays
            currentDisplay: root.currentDisplay
            shelf: root.shelf
            onQualityApplied: (w, h, fps, kbps) => {
                root.panel = ""
                root.qualityRequested(w, h, fps, kbps)
            }
            onDisplayPicked: index => {
                root.panel = ""
                root.displaySwitchRequested(index)
            }
            onCloseRequested: root.panel = ""
        }

        Rectangle {
            visible: notice.text !== "" && noticeTimer.running
            anchors.horizontalCenter: parent.horizontalCenter
            width: notice.implicitWidth + Theme.space4 * 2
            height: notice.implicitHeight + Theme.space2 * 2
            radius: Theme.radiusPill
            color: Theme.streamBar
            border.width: 1
            border.color: Theme.streamButton

            Text {
                id: notice
                anchors.centerIn: parent
                color: Theme.streamText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                Accessible.role: Accessible.AlertMessage
                Accessible.name: text
            }
        }
    }

    Timer {
        id: noticeTimer
        interval: Theme.durationSlow * 4
    }
    Timer {  // 鼠标移开后再留一会儿，免得擦边就收
        id: linger
        interval: Theme.durationSlow
    }
    Timer {  // 没激活时鼠标（或拖着的文件）离开工具条：一会儿后还不在上面就收面板
        id: away
        interval: Theme.durationSlow * 2
        onTriggered: if (root.panel !== "" && root.panel !== "files" && !root.active && !hover.hovered) root.panel = ""
    }
    Timer {  // 开流后先露 3 秒
        id: peek
        interval: Theme.durationSlow * 4
    }
}
