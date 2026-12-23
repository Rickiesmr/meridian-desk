// 设计系统基础组件：按钮（原型 .btn：高 34、圆角 10；主按钮强调色底、上半部一层高光、带同色阴影；普通按钮白底细边）。
// loading 时文字换成“请稍候…”、不可点；按下时缩到 0.96；一组里选中的那个打勾（checked）。
// 只依赖 Theme 和同目录的图标（docs/standards/frontend.md）。
import QtQuick
import QtQuick.Effects
import meridiandesk.theme
import "icons.js" as Icons

Rectangle {
    id: root

    /// 按钮文字，用动词写清点了会怎样（“连接”“取消请求”）
    property string text
    /// 样式：primary 主按钮（蓝底白字，一屏最多一个）、normal 普通、danger 危险；
    /// hud、stop 只用在串流工具条的深色玻璃上（原型 .rbar .btn 半透明白、.btn.stop 红底）
    property string kind: "normal"
    /// 小号（高 28，原型 .btn.sm）：设置页行里的按钮
    property bool small: false
    /// 正在处理：不能再点
    property bool loading: false
    /// 一组 hud 按钮里正在用的那个（显示缩放的几档）：文字前打勾、底色亮一档
    property bool checked: false
    /// 读屏名字（只有符号的按钮如“···”要给）
    property string accessibleName: text
    /// 被点了（鼠标或空格 / 回车）
    signal clicked()

    readonly property bool primary: kind === "primary"
    readonly property bool onGlass: kind === "hud" || kind === "stop"

    implicitHeight: small ? Theme.sizeControlHeight : Theme.sizeButtonHeight
    implicitWidth: label.implicitWidth + tick.space + (small ? Theme.space3 : Theme.space4) * 2
    radius: small ? Theme.radiusControl : Theme.radiusButton
    color: primary ? Theme.accent : kind === "hud" ? (checked ? Theme.streamSpinTrack : Theme.streamButton) : kind === "stop" ? Theme.streamStop : Theme.button
    border.width: activeFocus ? Theme.space1 / 2 + 1 : (primary || onGlass ? 0 : 1)
    border.color: activeFocus ? Theme.focus : Theme.hairline
    opacity: enabled ? 1 : 0.4
    scale: mouse.pressed ? 0.96 : 1
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: accessibleName
    // 读屏软件和系统自动化（Windows UI Automation、macOS 辅助功能）按下按钮走这里
    Accessible.onPressAction: if (enabled && !loading) root.clicked()
    Keys.onSpacePressed: if (enabled && !loading) root.clicked()
    Keys.onReturnPressed: if (enabled && !loading) root.clicked()

    Behavior on scale { NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve } }

    // 主按钮的同色阴影（原型 box-shadow 0 6px 16px accentShadow）
    layer.enabled: primary && enabled
    layer.effect: MultiEffect {
        shadowEnabled: true
        shadowColor: Theme.accentShadow
        shadowVerticalOffset: Theme.space1 + Theme.space1 / 2
        shadowBlur: 0.8
        blurMax: Theme.space4
    }

    Rectangle {  // 主按钮上半部的高光
        visible: root.primary
        anchors.fill: parent
        radius: root.radius
        gradient: Gradient {
            GradientStop { position: 0; color: Theme.selectionChip }
            GradientStop { position: 0.55; color: "transparent" }
        }
    }

    OdIcon {  // 勾用图标画，不写进文字：雅黑没有“✓”，和中文排在一起时能不能换到别的字体因机器而异
        id: tick
        /// 勾连同它和文字的间隔占多宽
        readonly property real space: visible ? width + Theme.space1 : 0
        visible: root.checked
        path: Icons.check
        color: label.color
        width: Theme.sizeChevron
        height: width
        anchors.right: label.left
        anchors.rightMargin: Theme.space1
        anchors.verticalCenter: parent.verticalCenter
    }

    Text {
        id: label
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: tick.space / 2
        text: root.loading ? qsTr("请稍候…") : root.text
        color: root.primary ? Theme.textOnAccent : root.onGlass ? Theme.streamText : (root.kind === "danger" ? Theme.red : Theme.text1)
        font.family: Theme.fontFamily
        font.pixelSize: root.small ? Theme.fontFootnote : Theme.fontBody
        font.weight: Theme.weightSemibold
    }

    MouseArea {
        id: mouse
        anchors.fill: parent
        enabled: root.enabled && !root.loading
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
