// 控制端串流的那一层（R-005、R-007，K-04），画面进程的首页（SessionWindow）：放行后把 moonlight 的 StreamSegue 推上页面栈出画面。
// 窗口模式下标题栏左边是标签条（TitleTabs，specs/006）、右边是「控制中心」按钮（TitlePill，R-046），全屏时改成屏幕顶上的工具条
// （StreamToolbar），都打开同一张菜单（ControlMenu）；文件传输是单独的窗口（FileTransferWindow，R-047）。会话里的提示（切到了哪块、缩放改成了多少、剪贴板截断）浮在画面顶上。
// 旧版被控端拖来的文件存好后右下角提示（FileToast，R-031）。
// 开发时（SessionModel.fakeStream）用替身画面代替 moonlight 的串流窗口。自己不显示任何东西；没在看的那台（SessionLink.front 为 false）小窗全收着。
// 串流窗口切全屏、窗口、最小化时播 WindowMorph 过渡（从哪到哪在 morph() 里算）。
import QtQuick
import QtQuick.Controls
import meridiandesk.app
import meridiandesk.theme

Item {
    id: layer

    /// 外层窗口（SessionWindow）的页面栈：StreamSegue 推到这里，串流结束它自己弹出
    readonly property var stack: StackView.view
    readonly property bool streaming: SessionModel.phase === SessionModel.Streaming
    /// 会话中，而且就是现在看着的这台：贴在画面上的小窗只在这时出现（specs/006）
    readonly property bool shown: streaming && SessionLink.front
    readonly property var current: SessionModel.displays.find(d => d.index === SessionModel.currentDisplay) || ({})
    /// 最近一次是窗口时串流窗口的位置（切回窗口时往这里缩）
    property rect windowRect
    /// 最小化前串流窗口的位置（从任务栏回来时往这里放大）
    property rect restoreRect

    /// 串流窗口要切全屏 / 窗口（0）或最小化（1）：此刻 SessionModel.windowed、minimized 还是切换前的样子
    function morph(action) {
        if (reducedMotion) return
        const s = pill.screen
        const screen = Qt.rect(s.virtualX, s.virtualY, s.width, s.height)
        const guess = Qt.rect(screen.x + screen.width * 0.1, screen.y + screen.height * 0.1, screen.width * 0.8, screen.height * 0.8)
        const dock = Qt.rect(screen.x + screen.width / 2 - 80, screen.y + screen.height - 48, 160, 40)
        let now = SessionModel.streamWindowRect()
        if (now.width <= 0) now = SessionModel.windowed ? (windowRect.width > 0 ? windowRect : guess) : screen
        if (action === 1) {
            restoreRect = now
            morphWindow.play(now, dock)
        } else if (SessionModel.minimized) {
            morphWindow.play(dock, restoreRect.width > 0 ? restoreRect : now)
        } else if (SessionModel.windowed) {
            windowRect = now
            morphWindow.play(now, screen)
        } else {
            morphWindow.play(screen, windowRect.width > 0 ? windowRect : guess)
        }
    }

    Connections {
        target: SessionModel
        function onStreamReady(appName) {
            layer.stack.push("qrc:/gui/StreamSegue.qml", { "session": SessionModel.takeSession(), "appName": appName })
        }
        function onNotice(text) {  // 没在看的那台说的（重连好了等）不弹：盖在别的电脑的画面上，看着像在说它（R-607）
            if (SessionLink.front) noticeBubble.show(text)
        }
        function onFileReceived(name, folderUrl) {
            fileToast.show(name, folderUrl)
        }
        function onWindowActionRequested(action) {
            layer.morph(action)
        }
    }

    /// 还没传完的文件数
    readonly property int transfers: SessionModel.transfer.queue.unfinished

    onStreamingChanged: if (!streaming) files.visible = false
    onShownChanged: if (!shown) menu.close()

    Connections {
        target: SessionLink
        function onNotice(text) { noticeBubble.show(text, true) }
        function onAskStop() {
            const f = streamWindow.frame
            menu.askStop(f.x + f.width, f.y + streamWindow.barHeight, pill.screen)
        }
    }

    /// 鼠标在控制中心的几个小窗上时，Alt+Tab、Win 键这类系统快捷键留给本机（R-043）
    readonly property bool pointerOver: titleTabs.pointerOver || pill.pointerOver || toolbar.pointerOver || menu.pointerOver
    onPointerOverChanged: SessionModel.setToolbarHovered(pointerOver)

    function toggleMenu(right, top, screen) {
        if (menu.visible) menu.close()
        else menu.openAt(right, top, screen)
    }

    StreamWindow {
        id: streamWindow
        active: layer.streaming
        overlay: pill
        lead: titleTabs
        standIn: SessionModel.fakeStream ? fake : null
        /// 在屏幕上时是不是全屏；不在时不算数
        readonly property string seen: !present ? "" : fullscreen ? "full" : "window"
        // 替身画面的“全屏”是最大化代替的，看着总是窗口，不能拿它来改
        onSeenChanged: if (seen !== "" && !SessionModel.fakeStream) SessionModel.streamSeen(seen === "full")
        onChanged: if (!fullscreen) SessionLink.windowMoved()  // 正在退出全屏那一下 windowed 已经变了、窗口还没缩，别把整块屏幕记成窗口大小
    }

    TitleTabs {
        id: titleTabs
        visible: layer.shown && streamWindow.present && !streamWindow.fullscreen
        barHeight: streamWindow.barHeight
        room: streamWindow.leadRoom
        tabs: SessionLink.tabs
        currentId: SessionLink.selfId
        onActivated: id => SessionLink.activate(id)
        onCloseRequested: id => SessionLink.close(id)
        onAddRequested: SessionLink.openDevices()
    }

    TitlePill {
        id: pill
        visible: layer.shown && streamWindow.present && !streamWindow.fullscreen
        barHeight: streamWindow.barHeight
        room: streamWindow.room
        linkKind: SessionModel.linkKind
        latencyMs: SessionModel.latencyMs
        reconnecting: SessionModel.reconnecting
        open: menu.visible
        transfers: layer.transfers
        onClicked: layer.toggleMenu(pill.x + pill.width, pill.y + pill.height + Theme.space2, pill.screen)
    }

    StreamToolbar {
        id: toolbar
        visible: layer.shown && streamWindow.fullscreen
        tabs: SessionLink.tabs
        currentId: SessionLink.selfId
        onActivated: id => SessionLink.activate(id)
        onCloseRequested: id => SessionLink.close(id)
        onAddRequested: SessionLink.openDevices()
        screen: pill.screen
        deviceName: SessionModel.deviceName
        linkKind: SessionModel.linkKind
        latencyMs: SessionModel.latencyMs
        reconnecting: SessionModel.reconnecting
        menuOpen: menu.visible
        onMenuRequested: (right, top) => layer.toggleMenu(right, top, toolbar.screen)
        onWindowToggleRequested: SessionModel.toggleWindowed()
        onMinimizeRequested: SessionModel.minimizeStream()
        onDisconnectRequested: {
            if (layer.transfers > 0) menu.askStop(toolbar.x + toolbar.width, toolbar.y + toolbar.height, toolbar.screen)
            else SessionLink.close(SessionLink.selfId, true)
        }
    }

    ControlMenu {
        id: menu
        session: SessionModel
        transfers: layer.transfers
        sessions: SessionLink.tabs.length
        sending: SessionLink.tabs.filter(t => t.busy).length
        stopNow: () => SessionLink.close(SessionLink.selfId, true)
        onStopAllRequested: SessionLink.closeAll()
        onFilesRequested: {
            // 全屏的串流画面会盖住别的窗口（Mac 上还自成一个空间）：先退回窗口，两个窗口能并排看
            if (streamWindow.fullscreen) SessionModel.toggleWindowed()
            files.open(streamWindow.frame, pill.screen)
        }
    }

    ToolbarNotice {
        id: noticeBubble
        frame: streamWindow.frame
        barHeight: streamWindow.barHeight
    }

    FileTransferWindow {
        id: files
        transfer: SessionModel.transfer
        deviceName: SessionModel.deviceName
    }

    FileToast {
        id: fileToast
    }

    WindowMorph {
        id: morphWindow
    }

    FakeStreamWindow {
        id: fake
        visible: layer.shown && SessionModel.fakeStream
        deviceName: SessionModel.deviceName
        displayName: layer.current.name || ""
        quality: SessionModel.quality
        onCloseRequested: SessionModel.disconnect()
        Component.onCompleted: if (SessionModel.fakeStream) { SessionLink.standIn = fake; SessionLink.stage = false }
    }
}
