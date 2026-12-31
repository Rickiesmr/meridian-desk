// 串流窗口标题栏左边的标签条（specs/006 R-602）：和 TitlePill 一样是贴在标题栏上的小窗，位置由 StreamWindow（C++）摆。
// 盖在系统画的标题文字上（StreamWindow 把那几个字藏掉），右边给拖动窗口留空。不接焦点：点它的时候键盘还归远程画面。
import QtQuick
import QtQuick.Window
import meridiandesk.theme

Window {
    id: root

    /// 标题栏高度（StreamWindow）
    property int barHeight
    /// 标题栏里给标签的宽度（StreamWindow.leadRoom）
    property int room
    /// 同 SessionTabs.tabs
    property alias tabs: strip.tabs
    /// 现在看着的是哪个标签
    property alias currentId: strip.currentId
    /// 鼠标在上面
    readonly property bool pointerOver: visible && hover.hovered
    /// 点了某个标签
    signal activated(string id)
    /// 点了某个标签的关闭
    signal closeRequested(string id)
    /// 点了加号
    signal addRequested()

    transientParent: null
    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowDoesNotAcceptFocus | Qt.NoDropShadowWindowHint
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：主界面不在前台时工具窗口默认会藏起来
    title: qsTr("标签页")
    color: Theme.streamTitle  // 不透明：标题栏固定是白的，下面的标题文字不能透上来
    minimumWidth: strip.least
    width: Math.max(minimumWidth, strip.width)
    height: strip.height + Theme.space1

    HoverHandler { id: hover }

    SessionTabs {
        id: strip
        y: Theme.space1 / 2
        height: Math.max(Theme.space5, Math.min(root.barHeight - Theme.space1 * 2, Theme.space6))
        room: root.room
        onActivated: id => root.activated(id)
        onCloseRequested: id => root.closeRequested(id)
        onAddRequested: root.addRequested()
    }
}
