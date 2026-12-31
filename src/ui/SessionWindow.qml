// 画面进程的外层窗口（specs/006 多设备标签页）：远程画面是 moonlight 自己的 SDL 窗口，这个窗口只在没有画面时出来，等待页
// （StreamSegue）、正在重连、断开说明，和画面窗口摆在同一个地方（SessionLink）；顶上也有标签条，等的时候能换到别的电脑。
// window、stackView、toolBar、streamSegueErrorDialog 这几个 id，和 window 的 meridiandeskStage，是 moonlight 串流页直接引用的，名字不能改。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import SystemProperties 1.0
import meridiandesk.app
import "session"
import "qrc:/gui"

ApplicationWindow {
    id: window

    /// StreamSegue 要显示、藏起外层窗口时改它（moonlight 补丁 stream-tabs）；没在前面的不许自己跳出来
    property alias meridiandeskStage: link.on
    /// 标签条占多高
    readonly property int stripHeight: Theme.space10

    title: SessionModel.deviceName
    width: Theme.sizeWindowWidth
    height: Theme.sizeWindowHeight
    minimumWidth: Theme.sizeWindowMinWidth
    minimumHeight: Theme.sizeWindowMinHeight
    color: Theme.streamCanvas
    visible: SessionLink.front && SessionLink.stage && !SessionModel.fakeStream

    QtObject {
        id: link
        /// 见 meridiandeskStage
        property bool on: true
        onOnChanged: SessionLink.stage = on
    }

    // 不让窗口自己关（会打断 visible 的绑定）：关它就是断开这台
    onClosing: close => {
        close.accepted = false
        if (SessionModel.phase === SessionModel.Failed) SessionModel.dismiss()
        else SessionLink.close(SessionLink.selfId, true)
    }

    Rectangle {
        id: strip
        z: 1
        width: parent.width
        height: window.stripHeight
        color: Theme.streamCanvas
        SessionTabs {
            anchors.verticalCenter: parent.verticalCenter
            x: Theme.space2
            onGlass: true
            height: Theme.sizeControlHeight
            room: parent.width - Theme.space2 * 2
            tabs: SessionLink.tabs
            currentId: SessionLink.selfId
            onActivated: id => SessionLink.activate(id)
            onCloseRequested: id => SessionLink.close(id)
            onAddRequested: SessionLink.openDevices()
        }
    }

    // 画面上的同一组快捷键（R-603）由串流库管；等待、重连时画面窗口没了，键盘在这里
    // Mac 上 Qt 说的 Ctrl 是 Command，Meta 才是键盘上的 Control，和串流库认的一致
    Shortcut { sequence: (Qt.platform.os === "osx" ? "Meta" : "Ctrl") + "+Alt+Shift+PgDown"; onActivated: SessionLink.step(1) }
    Shortcut { sequence: (Qt.platform.os === "osx" ? "Meta" : "Ctrl") + "+Alt+Shift+PgUp"; onActivated: SessionLink.step(-1) }

    StackView {
        id: stackView
        anchors.fill: parent
        anchors.topMargin: window.stripHeight
        focus: true
        initialItem: initialView  // meridiandesk::ui::homeView()：SessionLayer.qml
    }

    ReconnectOverlay {
        headroom: window.stripHeight
        others: SessionLink.tabs.length > 1
        reconnecting: SessionModel.phase === SessionModel.Streaming && SessionModel.reconnecting
        secondsDown: SessionModel.secondsDown
        ended: SessionModel.phase === SessionModel.Failed && SessionModel.dropped
        deviceName: SessionModel.deviceName
        reason: SessionModel.message
        onGiveUpRequested: SessionModel.disconnect()
        onDismissRequested: SessionModel.dismiss()
    }

    // moonlight 的串流页开始、结束时切 toolBar.visible；这里没有顶栏，给一个不显示的占位
    Item {
        id: toolBar
        visible: false
    }

    // 串流失败的提示（StreamSegue 填文字后打开）。同 moonlight main.qml：关掉时清空文字，下次串流重新用
    ErrorMessageDialog {
        id: streamSegueErrorDialog

        /// 关掉提示后退出（moonlight 命令行串流失败时设）
        property bool quitAfter: false

        onClosed: text = ""
        // StreamSegue 在 moonlight 报错时填文字、串流结束时有文字就弹框。正在重连时的断流和重开流失败由重连遮罩说明，
        // 不弹（SessionModel 先于 StreamSegue 收到同一个报错，所以这时已经是“正在重连”，K-09）
        // 组网服务已经说了会话为什么结束（对方断开、被收回）时同理：设备页的提示写了原因，moonlight 随后报的“会话已终止”不弹
        onTextChanged: if (text && (SessionModel.reconnecting || SessionModel.endedAfterStream)) text = ""
    }

    Component.onCompleted: {
        SessionLink.stageWindow = window
        SystemProperties.startAsyncLoad()  // 串流前 StreamSegue 等它查完硬件解码能力
    }
}
