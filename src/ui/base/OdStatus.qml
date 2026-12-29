// 设计系统基础组件：状态胶囊（原型 .st：圆点 + 文字）。颜色只表示状态，并且一定和文字一起出现（不只靠颜色区分）；
// 直连、被控中的圆点带呼吸波纹（motion.liveDot）。放在选中的蓝底行上时（onAccent）改成半透明白底白字。
import QtQuick
import meridiandesk.theme

OdGroove {
    id: root

    /// 显示的文字（errors.md「状态标签」的界面文字）
    property string text
    /// 颜色类别：direct / ok 绿、relay / warn 橙、linking（正在建立直连）不表态的灰字、busy 蓝、error 红、neutral 灰（照原型 kindOf）
    property string kind: "neutral"
    /// 放在强调色底上（选中的行）
    property bool onAccent: false
    /// 放在串流工具条的深色玻璃上（原型 .rbar .st：半透明白底，绿、橙换成深底上看得清的亮色）
    property bool onGlass: false
    /// 放在远程窗口的白色标题栏上：颜色固定用浅底的那套，不跟着系统深浅色变
    property bool onTitle: false
    /// 圆点不动：放在暂时看不见、又没设成不可见的地方时用。波纹会让它所在的窗口按屏幕刷新率一直重画
    property bool still: false

    readonly property color tone: onAccent ? Theme.textOnAccent
                                : onGlass ? (kind === "direct" || kind === "ok" ? Theme.streamGreen
                                             : kind === "busy" || kind === "linking" ? Theme.streamText : Theme.streamOrange)
                                : onTitle ? (kind === "direct" || kind === "ok" ? Theme.streamTitleGreen
                                             : kind === "linking" ? Theme.streamTitleText : Theme.streamTitleOrange)
                                : kind === "direct" || kind === "ok" ? Theme.green
                                : kind === "relay" || kind === "warn" ? Theme.orange
                                : kind === "busy" ? Theme.accent
                                : kind === "error" ? Theme.red
                                : Theme.text2

    visible: text.length > 0
    implicitHeight: label.implicitHeight + Theme.space1 + Theme.space1 / 2
    implicitWidth: label.implicitWidth + Theme.sizeStatusDot + Theme.space2 * 2 + Theme.space1 / 2
    radius: Theme.radiusPill
    glass: onGlass
    // 标题栏上整条都是一道槽（TitlePill 画），自己不再画底
    topColor: onTitle ? "transparent" : onAccent ? Theme.selectionChip : onGlass ? Theme.glassGrooveTop : Theme.grooveTop
    bottomColor: onTitle ? "transparent" : onAccent ? Theme.selectionChip : onGlass ? Theme.glassGrooveBottom : Theme.grooveBottom
    lipColor: onTitle || onAccent ? "transparent" : onGlass ? Theme.streamButton : Theme.sheen

    Rectangle {
        id: dot
        width: Theme.sizeStatusDot
        height: width
        radius: width / 2
        color: root.tone
        anchors.left: parent.left
        anchors.leftMargin: Theme.space2 - 1
        anchors.verticalCenter: parent.verticalCenter

        Rectangle {  // 呼吸波纹：从圆点放大到 2.8 倍并淡出
            id: ripple
            anchors.fill: parent
            radius: width / 2
            color: root.tone
            opacity: 0
            visible: !root.still && (root.kind === "direct" || root.kind === "busy")
            SequentialAnimation {
                running: ripple.visible && root.visible
                loops: Animation.Infinite
                ParallelAnimation {
                    NumberAnimation { target: ripple; property: "scale"; from: 1; to: 2.8; duration: Theme.durationBreathe * 0.7; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeCurve }
                    NumberAnimation { target: ripple; property: "opacity"; from: 0.6; to: 0; duration: Theme.durationBreathe * 0.7; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeCurve }
                }
                PauseAnimation { duration: Theme.durationBreathe * 0.3 }
            }
        }
    }

    Text {
        id: label
        text: root.text
        color: root.tone
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
        font.weight: Theme.weightMedium
        anchors.left: dot.right
        anchors.leftMargin: Theme.space1 + Theme.space1 / 2
        anchors.verticalCenter: parent.verticalCenter
    }
}
