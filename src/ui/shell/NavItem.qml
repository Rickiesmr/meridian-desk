// 侧栏的一个导航项（原型 .nav button；用户 2026-12-11 要侧栏“有层次感、有动态效果”）：彩色圆角图标块（同本机设置页的
// 图标块，蓝 / 绿 / 灰，块上半有一层高光）+ 名字。悬停时图标块微微放大、底色淡入，按下时缩一下；选中项名字加粗。
// 选中的浮起卡片由 Sidebar 画（在几项之间滑动），这里只管内容。打开窗口时各项按 order 依次从左边滑入一次。
import QtQuick
import meridiandesk.theme
import "../base"

Item {
    id: root

    /// 导航项名字
    property string text
    /// 图标路径（base/icons.js）
    property string icon
    /// 图标块颜色（Theme.tileBlue 等）
    property color tile: Theme.tileBlue
    /// 侧栏收起时只显示图标
    property bool compact: false
    /// 当前页（选中卡片停在这一项）
    property bool current: false
    /// 右侧红色数字角标（原型 .badge：本机设置上是缺几项权限加有没有新版本），0 不显示
    property int badge: 0
    /// 第几项：打开窗口时按它错开滑入（就是在侧栏导航 Column 里的位置）
    readonly property int order: Positioner.index
    /// 被点了（鼠标、空格、回车、读屏）
    signal clicked()

    implicitHeight: Theme.sizeIconBox
    activeFocusOnTab: true
    Accessible.role: Accessible.PageTab
    Accessible.name: badge > 0 ? qsTr("%1，%2 项待处理").arg(text).arg(badge) : text
    Accessible.selected: current
    Accessible.onPressAction: root.clicked()
    Keys.onSpacePressed: root.clicked()
    Keys.onReturnPressed: root.clicked()

    Rectangle {  // 悬停底色（选中项由 Sidebar 的浮起卡片盖住）
        anchors.fill: parent
        radius: Theme.radiusButton
        color: !root.current && pointer.containsMouse ? Theme.sidebarSelection : "transparent"
        Behavior on color { ColorAnimation { duration: reducedMotion ? 0 : Theme.durationFast } }
        border.width: root.activeFocus ? Theme.space1 / 2 : 0
        border.color: Theme.focus
    }

    Item {
        id: content
        anchors.fill: parent
        opacity: reducedMotion ? 1 : 0
        transform: Translate { id: slide; x: reducedMotion ? 0 : -Theme.space3 }

        Rectangle {
            id: tileBox
            width: Theme.sizeIconGlyph
            height: width
            radius: Theme.radiusControl - 1
            color: root.tile
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: root.compact ? (root.width - width) / 2 : Theme.space2
            scale: pointer.pressed ? 0.9 : pointer.containsMouse ? 1.08 : 1
            Behavior on scale {
                enabled: !reducedMotion
                NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
            }
            Rectangle {  // 上半的高光，图标块像一颗有厚度的糖
                anchors.fill: parent
                radius: parent.radius
                gradient: Gradient {
                    GradientStop { position: 0; color: Theme.selectionChip }
                    GradientStop { position: 0.55; color: "transparent" }
                }
            }
            OdIcon {
                anchors.centerIn: parent
                path: root.icon
                color: Theme.textOnAccent
                strokeWidth: 1.5
                width: Theme.sizeNavIcon
                height: Theme.sizeNavIcon
            }
        }

        Text {
            id: label
            visible: !root.compact
            text: root.text
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: root.current ? Theme.weightSemibold : Theme.weightRegular
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: tileBox.right
            anchors.leftMargin: Theme.space2 + Theme.space1
        }

        Rectangle {
            visible: root.badge > 0
            // 16 高，系统通知角标的大小（2026-12-12 用户：“红点1太大了”“这个红点还没有改，太大个了”）。
            // 位置直接算，不用锚点：原来收起 / 展开时在 anchors.top 和 anchors.verticalCenter 之间切换，侧栏一启动先收起再展开，
            // 切换那一下两个锚点同时生效，把它的高度撑成整行（38）而且回不去（anchors 改写高度会断开 height 绑定）。
            // 用真程序连测试组网服务、日志打出高度才查到；单独渲染时侧栏一直是展开的，看不出来。
            width: Math.max(Theme.space4, count.implicitWidth + Theme.space2)
            height: Theme.space4
            radius: Theme.space4 / 2
            color: Theme.red
            x: parent.width - width - (root.compact ? 0 : Theme.space3)
            y: root.compact ? 0 : (parent.height - height) / 2
            Text {
                id: count
                anchors.centerIn: parent
                text: root.badge > 99 ? "99+" : root.badge
                color: Theme.textOnAccent
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption - 1.5
                font.weight: Theme.weightSemibold
            }
        }
    }

    SequentialAnimation {  // 打开窗口时滑入一次，各项错开 order 个节拍
        id: enter
        PauseAnimation { duration: root.order * Theme.durationFast / 3 }
        ParallelAnimation {
            NumberAnimation { target: content; property: "opacity"; to: 1; duration: Theme.durationSwap; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
            NumberAnimation { target: slide; property: "x"; to: 0; duration: Theme.durationSwap; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
        }
    }
    Component.onCompleted: if (!reducedMotion) enter.start()

    MouseArea {
        id: pointer
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.clicked()
    }
}
