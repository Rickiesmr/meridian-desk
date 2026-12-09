// 控制端串流的那一层（R-005、R-007，K-04）：放行后把 moonlight 的 StreamSegue 推上页面栈出画面；串流中显示串流工具条，
// 把它的调画质、切显示器、断开交给 SessionModel；会话里的提示（切到了哪块、剪贴板截断）显示在工具条下方。
// 开发时（SessionModel.fakeStream）用替身画面代替 moonlight 的串流窗口。由设备页放一个，不显示任何东西。
import QtQuick
import onedesk.app

Item {
    id: layer

    /// 设备页所在的页面栈：StreamSegue 推到这里，串流结束它自己弹出
    property var stack
    readonly property bool streaming: SessionModel.phase === SessionModel.Streaming
    readonly property var current: SessionModel.displays.find(d => d.index === SessionModel.currentDisplay) || ({})

    Connections {
        target: SessionModel
        function onStreamReady(appName) {
            layer.stack.push("qrc:/gui/StreamSegue.qml", { "session": SessionModel.takeSession(), "appName": appName })
        }
        function onNotice(text) {
            toolbar.showNotice(text)
        }
    }

    StreamToolbar {
        id: toolbar
        visible: layer.streaming
        deviceName: SessionModel.deviceName
        linkKind: SessionModel.linkKind
        latencyMs: SessionModel.latencyMs
        displays: SessionModel.displays
        currentDisplay: SessionModel.currentDisplay
        quality: SessionModel.quality
        onQualityRequested: (w, h, fps, kbps) => SessionModel.changeQuality(w, h, fps, kbps)
        onDisplaySwitchRequested: index => SessionModel.switchDisplay(index)
        onDisconnectRequested: SessionModel.disconnect()
    }

    FakeStreamWindow {
        visible: layer.streaming && SessionModel.fakeStream
        deviceName: SessionModel.deviceName
        displayName: layer.current.name || ""
        quality: SessionModel.quality
        onCloseRequested: SessionModel.disconnect()
    }
}
