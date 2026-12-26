// 控制端串流的那一层（R-005、R-007，K-04）：放行后把 moonlight 的 StreamSegue 推上页面栈出画面；窗口模式下标题栏上有「控制中心」按钮
// （TitlePill，R-046），全屏时改成屏幕顶上的工具条（StreamToolbar），两个都打开同一张菜单（ControlMenu）；文件传输是单独的窗口
// （FileTransferWindow，R-047）。会话里的提示（切到了哪块、缩放改成了多少、剪贴板截断）浮在画面顶上。
// 断网重连（K-09）时盖上 ReconnectOverlay，重连没成、会话结束时它说明原因。旧版被控端拖来的文件存好后右下角提示（FileToast，R-031）。
// 开发时（SessionModel.fakeStream）用替身画面代替 moonlight 的串流窗口。由设备页放一个，不显示任何东西。
// 串流窗口切全屏、窗口、最小化时播 WindowMorph 过渡（从哪到哪在 morph() 里算）。
import QtQuick
import meridiandesk.app
import meridiandesk.theme

Item {
    id: layer

    /// 设备页所在的页面栈：StreamSegue 推到这里，串流结束它自己弹出
    property var stack
    readonly property bool streaming: SessionModel.phase === SessionModel.Streaming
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
        function onNotice(text) {
            noticeBubble.show(text)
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

    onStreamingChanged: if (!streaming) { menu.close(); files.visible = false }

    /// 鼠标在控制中心的几个小窗上时，Alt+Tab、Win 键这类系统快捷键留给本机（R-043）
    readonly property bool pointerOver: pill.pointerOver || toolbar.pointerOver || menu.pointerOver
    onPointerOverChanged: SessionModel.setToolbarHovered(pointerOver)

    function toggleMenu(right, top, screen) {
        if (menu.visible) menu.close()
        else menu.openAt(right, top, screen)
    }

    StreamWindow {
        id: streamWindow
        active: layer.streaming
        overlay: pill
        standIn: SessionModel.fakeStream ? fake : null
        /// 在屏幕上时是不是全屏；不在时不算数
        readonly property string seen: !present ? "" : fullscreen ? "full" : "window"
        onSeenChanged: if (seen !== "") SessionModel.streamSeen(seen === "full")
    }

    TitlePill {
        id: pill
        visible: layer.streaming && streamWindow.present && !streamWindow.fullscreen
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
        visible: layer.streaming && streamWindow.fullscreen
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
            else SessionModel.disconnect()
        }
    }

    ControlMenu {
        id: menu
        session: SessionModel
        transfers: layer.transfers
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

    ReconnectOverlay {
        reconnecting: layer.streaming && SessionModel.reconnecting
        secondsDown: SessionModel.secondsDown
        ended: SessionModel.phase === SessionModel.Failed && SessionModel.dropped
        deviceName: SessionModel.deviceName
        reason: SessionModel.message
        onGiveUpRequested: SessionModel.disconnect()
        onDismissRequested: SessionModel.dismiss()
    }

    FakeStreamWindow {
        id: fake
        visible: layer.streaming && SessionModel.fakeStream
        deviceName: SessionModel.deviceName
        displayName: layer.current.name || ""
        quality: SessionModel.quality
        onCloseRequested: SessionModel.disconnect()
    }
}
