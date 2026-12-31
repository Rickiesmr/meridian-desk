// 主窗口（design.md「主界面对齐原型」；原型 prototype/index.html 的 .window）：替换 moonlight 的 main.qml。
// 标题“Meridian Desk”、系统标题栏（拖动、贴靠、最大化都是系统的），Windows 11 上窗口底透明、透出 Mica 材质（meridiandeskui.cpp
// decorateMainWindow），没有材质时用不透明底。根页面栈铺满窗口：首页是 Shell（侧栏 + 内容），首次向导推在它上面盖住整个窗口。
// 远程画面不在这个进程里：每台电脑一个画面进程（SessionWindow.qml，specs/006），出画面时本窗口藏起来。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import meridiandesk.app

ApplicationWindow {
    id: window

    title: qsTr("Meridian Desk")
    width: Theme.sizeWindowWidth
    height: Theme.sizeWindowHeight
    minimumWidth: Theme.sizeWindowMinWidth
    minimumHeight: Theme.sizeWindowMinHeight
    // windowMaterial 由 meridiandeskui.cpp prepareMainWindow 给：有系统材质时底透明，侧栏、列表的半透明底叠在材质上
    color: windowMaterial ? "transparent" : Theme.windowSolid

    StackView {
        id: stackView
        anchors.fill: parent
        focus: true
        initialItem: initialView  // meridiandesk::ui::homeView()：Shell.qml
    }

    // 正在控制电脑时关它，只是收起来，画面照常（specs/006 R-608）；最后一台断开时跟着退出
    onClosing: close => {
        if (SessionHub.count > 0) {
            close.accepted = false
            SessionHub.quitWhenDone = true
            window.hide()
            SessionHub.showCurrent()  // 当前那台可能还藏着（在设备列表里断开了前一台），不留下一个窗口都没有
        } else if (SessionHub.phase !== SessionModel.Idle && SessionHub.phase !== SessionModel.Failed) {
            SessionHub.quitWhenDone = true  // 还在等第一台：撤回请求，跟着退出
            SessionHub.cancel()
        }
    }
    onVisibleChanged: if (visible) SessionHub.quitWhenDone = false

    Connections {
        target: SessionHub
        function onHideMain() { window.hide() }
        function onShowMain() {
            if (window.visibility === Window.Minimized || !window.visible) window.showNormal()
            window.raise()
            window.requestActivate()
        }
    }

    Component.onCompleted: {
        SessionHub.mainWindow = window
        window.show()
    }
}
