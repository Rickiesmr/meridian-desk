// 串流窗口切全屏、窗口、最小化时的过渡动画（用户 2026-12-11：“点击全屏、最小化也要有动态效果”）。
// 串流窗口是 moonlight 的 SDL 窗口，切换是一下子跳过去的（切全屏还要重建解码器，中间黑一下），系统的窗口动画对全屏的无边框窗口也不播。
// 这里在它上面放一个不接收鼠标键盘、不抢焦点的透明置顶小窗，画一个半透明的“窗框”从旧位置变到新位置并淡出：
// 最小化时缩向屏幕底部中间（任务栏），从任务栏回来时反过来，全屏和窗口之间在窗口位置和整块屏幕之间伸缩。
// 位置取自 SessionModel.streamWindowRect()；取不到（替身画面、Mac）时窗口位置按屏幕中间 80% 估。系统关了动画时不播。
import QtQuick
import QtQuick.Window
import meridiandesk.theme

Window {
    id: root

    flags: Qt.Tool | Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus
    transientParent: null
    color: "transparent"
    visible: false

    /// 从 a 变到 b（屏幕上的逻辑坐标 rect）
    function play(a, b) {
        const x0 = Math.min(a.x, b.x), y0 = Math.min(a.y, b.y)
        const x1 = Math.max(a.x + a.width, b.x + b.width), y1 = Math.max(a.y + a.height, b.y + b.height)
        anim.stop()
        root.x = x0
        root.y = y0
        root.width = Math.max(1, x1 - x0)
        root.height = Math.max(1, y1 - y0)
        ghost.x = a.x - x0
        ghost.y = a.y - y0
        ghost.width = a.width
        ghost.height = a.height
        ghost.opacity = 1
        toX.to = b.x - x0
        toY.to = b.y - y0
        toW.to = b.width
        toH.to = b.height
        root.visible = true
        anim.restart()
    }

    Rectangle {
        id: ghost
        radius: Theme.radiusWindow
        color: Theme.streamScrim
        border.width: Theme.space1 / 2
        border.color: Theme.streamButton
    }

    ParallelAnimation {
        id: anim
        NumberAnimation { id: toX; target: ghost; property: "x"; duration: Theme.durationBase; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
        NumberAnimation { id: toY; target: ghost; property: "y"; duration: Theme.durationBase; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
        NumberAnimation { id: toW; target: ghost; property: "width"; duration: Theme.durationBase; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
        NumberAnimation { id: toH; target: ghost; property: "height"; duration: Theme.durationBase; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
        NumberAnimation { target: ghost; property: "opacity"; from: 1; to: 0; duration: Theme.durationBase; easing.type: Easing.InQuad }
        onFinished: root.visible = false
    }
}
