// 被控端的发送浮窗（R-031；用户 2026-12-11：“被控时拖拽文件显示发送浮窗，开启后，可在被控时向主控端发送文件”）。
// 本机正被控制、本机设置「被控时拖拽文件显示发送浮窗」开着时，屏幕右侧竖着居中一张小卡片；电脑前的人把文件拖进来，
// 就逐个发给正在控制的人（FileSender → 组网服务 → 控制端存进「下载」）。和提示条一样是独立顶层窗口：无边框、总在最前、
// 不进任务栏、不抢焦点（拖放不需要焦点）；关不掉，要关去本机设置。开关存在 meridiandesk.ini 的 host/dropSendPad，主界面改了
// 这里每次会话开始时重读（后台模式和主界面是两个进程，Settings 不会自己同步）。
// 控制端在串流工具条“文件传输”面板里放了文件时（R-035），卡片下半截列出“对方放上来的文件”（SharedFileList）；
// 开关关着时卡片只显示这一截，有文件才出来；对方新放上文件时闪三下。本机复制的文件对方能下载时写一行（R-035 反方向）。
// 和提示条不同，这张卡片进推流画面（meridiandeskui.cpp 按 objectName 放过）：控制者自己也能点「下载」，被控电脑前没人时文件也传得过去。
// 可以收起（用户 2026-12-11：“这个无法收起来”）：收成屏幕右边的小方块（FileDropTab），照样能拖、会闪；每次新会话重新展开。
import QtQuick
import QtQuick.Window
import QtCore
import meridiandesk.theme
import meridiandesk.app
import "../base"

Window {
    id: root
    objectName: "fileDropPad"  // meridiandeskui.cpp 认它：唯一进推流画面的后台模式窗口

    /// AgentModel：会话编号、控制者名字
    property var agent
    /// 这次会话开始时读到的开关
    property bool enabledNow: true
    /// 上次看到的会话编号：AgentModel 的属性都用 changed 通知，靠它认出“换了一次会话”
    property string seenId
    /// 已经闪过的对方文件编号：只有新放上来的才闪
    property var seenOffers: []
    /// 闪的亮半拍
    property bool flashing
    /// 收成右边的小方块；新会话开始时回到展开
    property bool collapsed
    /// 展开的程度 0～1：卡片从右边滑进来、淡入（用户 2026-12-12：“点击这个按钮展开时要有动态效果”）。动画中窗口保持卡片大小，
    /// 收完才缩成小方块，不在动画里逐帧改窗口大小（Win 上逐帧改大小会一顿一顿）
    property real reveal: collapsed ? 0 : 1
    Behavior on reveal { enabled: !reducedMotion; NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve } }
    readonly property bool open: reveal > 0
    /// 用户把小方块上下拖过的距离（相对屏幕正中，像素）。只在后台模式这次运行里记着
    property real centerOffset

    readonly property bool hovering: drop.containsDrag || tab.containsDrag || flashing

    transientParent: null
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：程序不在前台时也显示（工具窗口默认会藏起来，后台模式从不在前台）
    color: "transparent"
    visible: agent.bannerVisible && (enabledNow || agent.offers.length > 0 || agent.shelf.files.length > 0)
    width: !open ? tab.width : agent.offers.length > 0 ? Theme.sizeNotice : Theme.sizeNotice * 2 / 3
    height: !open ? tab.height : card.height
    x: Screen.virtualX + Screen.width - width - Theme.space4
    // 跟着小方块：展开后发送图标同一高度、「收起」落在小方块原处（用户 12-12：“为什么再次点击图标会位移”）
    y: Screen.virtualY + Math.max(0, Math.min(Screen.height - height, (Screen.height - tab.height) / 2 + centerOffset
        + (!open ? 0 : (tab.height - Theme.sizeIconBox * 3 / 4) / 2 - Theme.space3)))

    Settings {
        id: prefs
        category: "host"
    }
    Connections {
        target: root.agent
        function onChanged() {
            const ids = root.agent.offers.map(o => o.id)
            if (ids.some(id => root.seenOffers.indexOf(id) < 0))
                flash.restart()
            root.seenOffers = ids
            if (root.agent.requestId === root.seenId)
                return
            root.seenId = root.agent.requestId
            root.collapsed = false
            prefs.sync()
            root.enabledNow = String(prefs.value("dropSendPad", true)) !== "false"
        }
    }
    SequentialAnimation {
        id: flash
        loops: 3
        PropertyAction { target: root; property: "flashing"; value: true }
        PauseAnimation { duration: Theme.durationBase }
        PropertyAction { target: root; property: "flashing"; value: false }
        PauseAnimation { duration: Theme.durationBase }
    }
    FileSender {
        id: sender
        requestId: root.agent.requestId
    }
    FileFetcher {
        id: fetcher
        requestId: root.agent.requestId
    }

    FileDropTab {  // 收起后的小方块
        id: tab
        visible: !root.open
        hovering: root.hovering
        offers: root.agent.offers.length
        accepting: root.enabledNow
        onExpandRequested: root.collapsed = false
        onDropped: urls => sender.send(urls)
        onMoveBy: dy => root.centerOffset = Math.max(-(Screen.height - height) / 2, Math.min((Screen.height - height) / 2, root.centerOffset + dy))
    }

    Rectangle {
        id: card
        visible: root.open
        opacity: root.reveal
        transform: Translate { x: (1 - root.reveal) * card.width / 3 }
        width: parent.width
        height: col.implicitHeight + Theme.space3 * 2
        radius: Theme.radiusGroup
        color: root.hovering ? Theme.tintBlue : Theme.card
        border.width: root.hovering ? Theme.space1 / 2 : 1
        border.color: root.hovering ? Theme.accent : Theme.hairline
        Behavior on color { ColorAnimation { duration: Theme.durationFast } }

        Column {
            id: col
            x: Theme.space3
            y: Theme.space3
            width: parent.width - Theme.space3 * 2
            spacing: Theme.space1

            Row {
                visible: root.enabledNow
                spacing: Theme.space2
                SendTile {}
                Text {
                    width: col.width - Theme.sizeIconBox * 3 / 4 - Theme.space2 - fold.width
                    anchors.verticalCenter: parent.verticalCenter
                    text: sender.state === "sending" ? qsTr("正在发送 %1").arg(sender.name)
                        : sender.state === "sent" ? qsTr("已发送") + "  " + sender.name
                        : qsTr("发送文件")
                    elide: Text.ElideMiddle
                    color: Theme.text1
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontFootnote
                    font.weight: Theme.weightSemibold
                }
            }
            Text {
                visible: root.enabledNow
                width: parent.width
                text: sender.state === "error" ? sender.message
                    : sender.state === "sending" ? qsTr("%1%").arg(Math.floor(sender.progress * 100))
                        + (sender.queued > 0 ? qsTr("，还有 %1 个").arg(sender.queued) : "")
                    : qsTr("拖文件到这里，发给 %1").arg(root.agent.who)
                wrapMode: Text.Wrap
                color: sender.state === "error" ? Theme.red : Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
            }
            PadProgress {  // 只在发的时候
                visible: sender.state === "sending"
                width: parent.width
                progress: sender.progress
            }
            Text {  // 本机复制、对方可下载的文件（R-035 反方向）
                visible: root.agent.shelf.files.length > 0
                width: parent.width - (root.enabledNow ? 0 : fold.width)  // 没有标题行时第一行让开「收起」
                text: qsTr("%1 可以下载你复制的 %2 个文件").arg(root.agent.who).arg(root.agent.shelf.files.length)
                wrapMode: Text.Wrap
                color: Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
            }
            Rectangle {  // 发送和下载两截之间的分隔线
                visible: root.enabledNow && shared.visible
                width: parent.width
                height: 1
                color: Theme.hairline
            }
            SharedFileList {
                id: shared
                visible: root.agent.offers.length > 0
                width: parent.width
                offers: root.agent.offers
                fetcher: fetcher
            }
        }

        PadFoldButton {  // 「收起」：箭头朝右，意思是收到屏幕右边去
            id: fold
            z: 1  // 压在 DropArea 上面，点得到
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.margins: Theme.space2
            onClicked: root.collapsed = true
        }

        DropArea {
            id: drop
            enabled: root.enabledNow
            anchors.fill: parent
            onDropped: d => {
                sender.send(d.urls)
                d.acceptProposedAction()
            }
        }
    }
}
