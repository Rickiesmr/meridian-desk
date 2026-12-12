// 主窗口（design.md「主界面对齐原型」；原型 prototype/index.html 的 .window）：替换 moonlight 的 main.qml。
// 标题“Meridian Desk”、系统标题栏（拖动、贴靠、最大化都是系统的），Windows 11 上窗口底透明、透出 Mica 材质（meridiandeskui.cpp
// decorateMainWindow），没有材质时用不透明底。根页面栈铺满窗口：首页是 Shell（侧栏 + 内容），首次向导和 moonlight 的
// 串流页（StreamSegue）推在它上面盖住整个窗口。window、stackView、toolBar、streamSegueErrorDialog 这几个 id 是 moonlight
// 串流页直接引用的，名字不能改。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import SystemProperties 1.0
import meridiandesk.app
import "qrc:/gui"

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

    // moonlight 的串流页开始、结束时切 toolBar.visible；Meridian Desk没有顶栏，给一个不显示的占位
    Item {
        id: toolBar
        visible: false
    }

    // 串流失败的提示（StreamSegue 填文字后打开）。同 moonlight main.qml：关掉时清空文字，下次串流重新用
    ErrorMessageDialog {
        id: streamSegueErrorDialog

        /// 关掉提示后退出（moonlight 命令行串流失败时设）
        property bool quitAfter: false

        onClosed: {
            if (quitAfter)
                Qt.quit()
            text = ""
        }
        // StreamSegue 在 moonlight 报错时填文字、串流结束时有文字就弹框。正在重连时的断流和重开流失败由重连遮罩说明，
        // 不弹（SessionModel 先于 StreamSegue 收到同一个报错，所以这时已经是“正在重连”，K-09）
        // 组网服务已经说了会话为什么结束（对方断开、被收回）时同理：设备页的提示写了原因，moonlight 随后报的“会话已终止”不弹
        onTextChanged: if (text && (SessionModel.reconnecting || SessionModel.endedAfterStream)) text = ""
    }

    Component.onCompleted: {
        SystemProperties.startAsyncLoad()  // 串流前 StreamSegue 等它查完硬件解码能力
        window.show()
    }
}
