// 被控提示条（design.md 3b ControlBanner；R-012、单向门 U-4 先显示再推流；术语表「被控提示条」）：
// 屏幕顶部居中的胶囊条，写谁在控制，带“断开”。控制方关不掉：无边框、总在最前、不进任务栏、不接焦点，没有关闭按钮，
// 关窗请求（Alt+F4、⌘W、系统发来的关闭）一律拒绝（T-R012-1）。
// 真正画到屏幕上（第一帧交换完）才发 shown，后台模式据此回报组网服务，组网服务这时才放行推流。
import QtQuick
import QtQuick.Window
import onedesk.theme
import "../base"

Window {
    id: root

    /// 控制者显示名（组网账号的显示名）
    property string who
    /// 控制者用的电脑
    property string fromDevice
    /// 对方掉线、正在重连
    property bool reconnecting: false
    /// 提示条已经画到屏幕上（每次从隐藏变显示后发一次）
    signal shown()
    /// 点了“断开”
    signal disconnectRequested()

    /// 内部用：刚变为显示、还在等第一帧画完
    property bool pendingShown: false

    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：程序不在前台时也显示（工具窗口默认会藏起来，后台模式从不在前台）
    color: "transparent"
    width: pill.implicitWidth
    height: pill.implicitHeight
    x: Screen.virtualX + (Screen.width - width) / 2
    y: Screen.virtualY + Theme.space2

    /// 再画一帧、画好后发 shown（组网服务重发提示条、要这一次的回报时；提示条可能一直显示着）
    function redrawAndReport() {
        pendingShown = true
        root.update()
    }

    onVisibleChanged: if (visible) pendingShown = true
    onClosing: close => close.accepted = false
    onFrameSwapped: {
        if (pendingShown) {
            pendingShown = false
            root.shown()
        }
    }

    Rectangle {
        id: pill
        anchors.fill: parent
        implicitWidth: text.implicitWidth + end.implicitWidth + Theme.space4 * 3
        implicitHeight: end.implicitHeight + Theme.space2 * 2
        radius: Theme.radiusPill
        color: Theme.accent

        Text {
            id: text
            anchors.left: parent.left
            anchors.leftMargin: Theme.space4
            anchors.verticalCenter: parent.verticalCenter
            color: Theme.textOnAccent
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: Theme.weightMedium
            text: root.reconnecting
                  ? qsTr("%1（%2）正在控制这台电脑（正在重连）").arg(root.who).arg(root.fromDevice)
                  : qsTr("%1（%2）正在控制这台电脑").arg(root.who).arg(root.fromDevice)
        }

        OdButton {
            id: end
            text: qsTr("断开")
            anchors.right: parent.right
            anchors.rightMargin: Theme.space2
            anchors.verticalCenter: parent.verticalCenter
            onClicked: root.disconnectRequested()
        }
    }
}
