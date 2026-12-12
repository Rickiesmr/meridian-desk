// 防窥模式的遮挡画面（R-037，用户 2026-12-12 要求）：被控时盖住这台电脑的一块屏幕（每块屏幕一个，AgentRoot 里按屏幕建），
// 满屏是一行行冒出来的 Go 代码，中间写「AI 操作中」，电脑前的人看不到对方在做什么。
// 控制的人不受影响，靠两件事，缺一不可：
//   - 不进推流画面：和提示条一样由后台模式在显示前排除出屏幕采集（meridiandeskui.cpp → captureguard），系统接受了才把
//     captureExcluded 置真；没接受（老系统、以后新插的屏幕还没处理）就不显示——宁可这块屏幕不防窥，也不能让控制的人只看到代码；
//   - 不挡操作：鼠标键盘穿过去（WindowTransparentForInput），不抢焦点。
// Mac 先不显示：有开发者反馈 macOS 15 起屏幕录制不一定认“不采集这个窗口”，要真机验过（spec「待复核」R-037）。
import QtQuick
import QtQuick.Window
import meridiandesk.theme

Window {
    id: root

    /// 这块屏幕现在该盖住（被控中、开关开着）
    property bool active
    /// 系统已接受“采集时跳过这个窗口”；由后台模式的 C++ 设
    property bool captureExcluded

    readonly property bool shown: active && captureExcluded && Qt.platform.os === "windows"

    transientParent: null
    // 穿透输入那一项必须和前面写在同一个表达式里：0.1.28 把下面的 Mac 属性插进了两行之间，这一项被接到属性上，
    // 窗口没有穿透，开着防窥时控制的人鼠标全被它挡住（用户 2026-12-12：“开了防窥画面就无法用鼠标”）
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
        | Qt.WindowTransparentForInput
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：程序不在前台时也显示（工具窗口默认会藏起来，后台模式从不在前台）
    color: Theme.coverCanvas
    x: screen.virtualX
    y: screen.virtualY
    width: screen.width
    height: screen.height
    visible: shown

    onShownChanged: if (shown) Qt.callLater(code.restart)  // 等窗口拿到整块屏幕的大小再填，不然只填满一小截

    CodeRain {
        id: code
        anchors.fill: parent
        running: root.shown
    }

    Rectangle {  // 中间的「AI 操作中」
        anchors.centerIn: parent
        width: label.implicitWidth + Theme.space6 * 2
        height: label.implicitHeight + Theme.space4 * 2
        radius: height / 2
        color: Theme.coverPill
        border.width: 1
        border.color: Theme.coverPillBorder
        Row {
            id: label
            anchors.centerIn: parent
            spacing: Theme.space3
            Rectangle {  // 呼吸的小绿点：在动，说明不是死机
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.space3
                height: width
                radius: width / 2
                color: Theme.green
                SequentialAnimation on opacity {
                    running: root.shown
                    loops: Animation.Infinite
                    NumberAnimation { to: 0.25; duration: Theme.durationBreathe * 3 / 8; easing.type: Easing.InOutSine }
                    NumberAnimation { to: 1; duration: Theme.durationBreathe * 3 / 8; easing.type: Easing.InOutSine }
                }
            }
            Text {
                text: qsTr("AI 操作中")
                color: Theme.coverText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontStat * 2  // 隔着一段距离也看得清
                font.weight: Theme.weightSemibold
            }
        }
    }
}
