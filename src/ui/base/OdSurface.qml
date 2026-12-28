// 设计系统基础组件：台面，凡是“高出来一层”的东西都用它（卡片、按键、浮层、控制中心的玻璃面板）。
// 用户 2026-12-28：“感觉没有质感……要有深层的东西”。光从上面来：上亮下暗的渐变、顶边一道受光线、一圈细边、底下的影子，
// 四样一起才像有厚度；lift 决定影子多深。凹下去的用 OdGroove。
// 影子用 RectangularShadow 不用 layer + MultiEffect：后者要先把整块画成贴图，字会发虚，半透明底上还泛一圈青边（原来的按钮就是）。
import QtQuick
import QtQuick.Effects
import meridiandesk.theme

Rectangle {
    id: root

    /// 浮在远程画面上的深色玻璃（控制中心、工具条），不跟系统深浅色
    property bool glass: false
    /// 离底下多高：0 贴着、1 卡片、2 按键、3 浮层
    property int lift: 1
    /// 面的上半
    property color topColor: glass ? Theme.glassTop : Theme.surfaceTop
    /// 面的下半
    property color bottomColor: glass ? Theme.glassBottom : Theme.surfaceBottom
    /// 细边
    property color edgeColor: glass ? Theme.streamButton : Theme.hairline
    /// 顶边受光的那道线
    property color sheenColor: glass ? Theme.glassSheen : Theme.sheen
    /// 影子
    property color shadeColor: lift === 3 ? Theme.shadeFloat : Theme.shade

    radius: Theme.radiusGroup
    border.width: 1
    border.color: edgeColor
    gradient: Gradient {
        GradientStop { position: 0; color: root.topColor }
        GradientStop { position: 1; color: root.bottomColor }
    }

    RectangularShadow {
        z: -1
        visible: root.lift > 0
        anchors.fill: parent
        radius: root.radius
        color: root.shadeColor
        offset.y: root.lift === 3 ? Theme.space2 : root.lift === 2 ? 1 : Theme.space1 / 2
        blur: root.lift === 3 ? Theme.space6 : root.lift === 2 ? Theme.space1 : Theme.space3
    }
    Rectangle {  // 受光线：两头淡掉，才像圆角上的反光而不是画了条线
        x: root.radius / 2
        y: 1
        width: parent.width - x * 2
        height: 1
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: "transparent" }
            GradientStop { position: 0.3; color: root.sheenColor }
            GradientStop { position: 0.7; color: root.sheenColor }
            GradientStop { position: 1; color: "transparent" }
        }
    }
}
