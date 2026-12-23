// 控制端串流的那一层（R-005、R-007，K-04）：放行后把 moonlight 的 StreamSegue 推上页面栈出画面；串流中显示串流工具条，
// 把它的调画质、切显示器、改显示缩放、断开交给 SessionModel；会话里的提示（切到了哪块、缩放改成了多少、剪贴板截断）显示在工具条下方。
// 断网重连（K-09）时盖上 ReconnectOverlay，重连没成、会话结束时它说明原因。被控端拖来的文件存好后右下角提示（FileToast，R-031）。
// 开发时（SessionModel.fakeStream）用替身画面代替 moonlight 的串流窗口。由设备页放一个，不显示任何东西。
// 串流窗口切全屏、窗口、最小化时播 WindowMorph 过渡（从哪到哪在 morph() 里算）。
import QtQuick
import meridiandesk.app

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
        const s = toolbar.screen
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
            toolbar.showNotice(text)
        }
        function onFileReceived(name, folderUrl) {
            fileToast.show(name, folderUrl)
        }
        function onWindowActionRequested(action) {
            layer.morph(action)
        }
    }

    StreamToolbar {
        id: toolbar
        visible: layer.streaming
        deviceName: SessionModel.deviceName
        linkKind: SessionModel.linkKind
        latencyMs: SessionModel.latencyMs
        reconnecting: SessionModel.reconnecting
        displays: SessionModel.displays
        currentDisplay: SessionModel.currentDisplay
        scaleBusy: SessionModel.scaleBusy
        quality: SessionModel.quality
        liveBitrateKbps: SessionModel.liveBitrateKbps
        windowed: SessionModel.windowed
        shelf: SessionModel.shelf
        direct: SessionModel.direct
        onQualityRequested: (w, h, fps, kbps) => SessionModel.changeQuality(w, h, fps, kbps)
        onDisplaySwitchRequested: index => SessionModel.switchDisplay(index)
        onDisplayScaleRequested: (index, step) => SessionModel.setDisplayScale(index, step)
        onWindowToggleRequested: SessionModel.toggleWindowed()
        onMinimizeRequested: SessionModel.minimizeStream()
        onDisconnectRequested: SessionModel.disconnect()
        onPointerOverChanged: SessionModel.setToolbarHovered(pointerOver)  // R-043：在工具条上时系统快捷键留给本机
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
        visible: layer.streaming && SessionModel.fakeStream
        deviceName: SessionModel.deviceName
        displayName: layer.current.name || ""
        quality: SessionModel.quality
        onCloseRequested: SessionModel.disconnect()
    }
}
