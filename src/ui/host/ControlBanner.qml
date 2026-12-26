// 被控提示条（design.md 3b ControlBanner；R-012、单向门 U-4 先显示再推流；术语表「被控提示条」）。
// 2026-12-12 起不再画蓝色胶囊条（用户截图：“把这个蓝色隐藏起来，根本不需要用它”；Mac 的截屏不认“不采集这个窗口”，
// 控制的人在画面顶上也看得到它）。窗口本身保留成 1 像素、全透明、鼠标穿透：准入仍按“画到屏幕上（第一帧交换完）才发 shown，
// 后台模式据此回报组网服务，组网服务这时才放行推流”走，组网服务和准入状态机一行不改。
// 电脑前的人知道被控靠：Mac 菜单栏系统自己的屏幕共享图标、对方打开文件传输时的通知（发送浮窗 0.1.52 起没有了）；要断开去主界面关「允许被控」。
// 关窗请求（Alt+F4、⌘W、系统发来的关闭）一律拒绝（T-R012-1）。
import QtQuick
import QtQuick.Window

Window {
    id: root

    /// 已经画到屏幕上（每次从隐藏变显示后发一次）
    signal shown()

    /// 内部用：刚变为显示、还在等第一帧画完
    property bool pendingShown: false

    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
        | Qt.WindowTransparentForInput
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：程序不在前台时也显示（工具窗口默认会藏起来，后台模式从不在前台）
    title: "meridiandesk-hide:banner"  // Mac 上推流进程截屏时跳过这个前缀的窗口（Sunshine 补丁 mac-sck-capture）
    color: "transparent"
    width: 1
    height: 1
    x: Screen.virtualX
    y: Screen.virtualY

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
}
