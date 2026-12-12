// 侧栏收起 / 张开按钮（用户 2026-12-11：“侧边栏菜单支持一键缩放和张开，默认张开”；先放在品牌图标旁边，用户嫌和图标
// 挤在一起，改放侧栏最底下）。张开时是“‹ 收起侧栏”一行，收起时只剩一颗圆钮、箭头朝右；箭头转向和侧栏宽度一起弹过去。
// 窗口窄于 Theme.breakMedium 时侧栏本来就只剩图标、张不开，Sidebar 把它藏起来。
import QtQuick
import QtQuick.Effects
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Item {
    id: root

    /// 侧栏现在是收起的（只画圆钮，不写字）
    property bool collapsed: false
    /// 点了（鼠标、空格、回车、读屏）
    signal toggled()

    implicitWidth: collapsed ? knob.width : knob.width + Theme.space2 + label.implicitWidth + Theme.space2
    implicitHeight: knob.height
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: collapsed ? qsTr("张开侧栏") : qsTr("收起侧栏")
    Accessible.onPressAction: root.toggled()
    Keys.onSpacePressed: root.toggled()
    Keys.onReturnPressed: root.toggled()

    Rectangle {
        id: knob
        width: Theme.space5 + Theme.space1
        height: width
        radius: width / 2
        color: Theme.card
        border.width: root.activeFocus ? Theme.space1 / 2 : 1
        border.color: root.activeFocus ? Theme.focus : Theme.hairline
        scale: pointer.pressed ? 0.9 : pointer.containsMouse ? 1.1 : 1
        Behavior on scale {
            enabled: !reducedMotion
            NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
        }
        layer.enabled: true
        layer.effect: MultiEffect {
            shadowEnabled: true
            shadowColor: Theme.artShadow
            shadowOpacity: 0.4
            shadowVerticalOffset: 1
            shadowBlur: 0.4
            blurMax: Theme.space2
        }

        Item {  // 箭头路径画在 7×12 的左半边（icons.js），挪到正中，转向时才绕自己的中心转
            anchors.centerIn: parent
            width: Theme.sizeChevron
            height: width
            rotation: root.collapsed ? 0 : 180
            Behavior on rotation {
                enabled: !reducedMotion
                NumberAnimation { duration: Theme.durationSelect; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
            }
            OdIcon {
                x: (parent.width - 7) / 2  // 路径占 x 1～6，中心 3.5 挪到 6
                width: Theme.sizeChevron
                height: width
                viewSize: Theme.sizeChevron
                path: Icons.chevron
                color: pointer.containsMouse ? Theme.accent : Theme.text2
                strokeWidth: 1.6
            }
        }
    }

    Text {
        id: label
        visible: !root.collapsed
        anchors.left: knob.right
        anchors.leftMargin: Theme.space2
        anchors.verticalCenter: knob.verticalCenter
        text: qsTr("收起侧栏")
        color: pointer.containsMouse ? Theme.text1 : Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }

    MouseArea {
        id: pointer
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.toggled()
    }
}
