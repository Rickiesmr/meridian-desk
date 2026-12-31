// 开发用替身画面（K-04）：假组网里没有推流进程，放行后主界面不开 moonlight，打开这个窗口代替串流窗口，
// 用来验串流工具条（调画质、切显示器、剪贴板、断开）走真组网服务。只在设了 MERIDIANDESK_IPC 和 MERIDIANDESK_FAKE_STREAM=1 时出现
// （SessionModel.fakeStream），发布版正常安装时不会有。窗口上写清现在“推”的是哪块显示器、什么画质。
import QtQuick
import QtQuick.Window
import meridiandesk.theme
import meridiandesk.app

Window {
    id: root

    /// 连的是哪台电脑
    property string deviceName
    /// 正在推的显示器名字
    property string displayName
    /// 这次连接的画质：{ width, height, fps, bitrateKbps }
    property var quality: ({})
    /// 关了窗口：和关掉真串流窗口一样，就是断开
    signal closeRequested()

    // 照着工具条的“全屏 / 窗口”“最小化”动（SessionModel.windowActionRequested）。替身画面的“全屏”用最大化代替，
    // 不盖住开发机整块屏幕；从任务栏还原时同真串流一样只还原、不切换
    Connections {
        target: SessionModel
        // 只在替身画面正显示着时照做。真串流时这个窗口也建着、只是不显示，原来工具条点“最小化”“全屏 / 窗口”它也照着
        // showMinimized / showMaximized，把自己显示了出来，最大化后半透明盖住整块屏幕，像卡死了（2026-12-11 用户实测）
        enabled: root.visible
        function onWindowActionRequested(action) {
            if (action === 1)
                root.showMinimized()
            else  // 等 SessionModel 改完 windowed 再看该是哪种（从任务栏还原时 windowed 不变）
                Qt.callLater(() => SessionModel.windowed ? root.showNormal() : root.showMaximized())
        }
    }

    // 从全屏的那台换过来（specs/006）：露出来时也是全屏
    onVisibleChanged: if (visible && !SessionModel.windowed) Qt.callLater(root.showMaximized)

    transientParent: null  // 外层窗口藏着，跟着它的话自己也出不来
    title: qsTr("%1（开发用替身画面）").arg(deviceName)
    width: Theme.sizeWindowMinWidth * 1.25
    height: Theme.sizeWindowMinHeight * 1.1
    color: Theme.field
    // 不让窗口自己关（会打断 visible 的绑定，下次连接就不出来了）：交给 SessionModel 断开，它把 visible 绑回 false
    onClosing: close => {
        close.accepted = false
        root.closeRequested()
    }

    Column {
        anchors.centerIn: parent
        spacing: Theme.space3

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("开发用替身画面：假组网里没有真推流")
            color: Theme.text3
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("%1 · %2").arg(root.deviceName).arg(root.displayName)
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontTitle2
            font.weight: Theme.weightSemibold
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("%1×%2　%3 帧每秒　%4 兆比特每秒").arg(root.quality.width).arg(root.quality.height)
                  .arg(root.quality.fps).arg(Math.round(root.quality.bitrateKbps / 1000))
            color: Theme.text2
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
        }
    }
}
