// 设计系统基础组件：滑块（串流工具条画质面板的码率，K-04；原型 prototype/index.html 的码率滑条）。
// 用 Qt Quick Controls 的 Slider 拿键盘操作和读屏，轨道是凹槽、走过的部分发蓝光、白瓷圆钮按住时大一点。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme

Slider {
    id: root

    /// 读屏念的名字（“码率”）
    property string label
    /// 放在控制中心的深色玻璃上
    property bool onGlass: false

    implicitHeight: Theme.sizeControlHeight
    implicitWidth: Theme.sizeInspector / 2
    activeFocusOnTab: true
    Accessible.name: label

    background: OdGroove {
        x: root.leftPadding
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: root.availableWidth
        height: Theme.space1 + 2
        radius: height / 2
        glass: root.onGlass

        Rectangle {  // 走过的部分：一条发亮的蓝
            width: root.visualPosition * (parent.width - root.handle.width) + root.handle.width / 2
            height: parent.height
            radius: height / 2
            gradient: Gradient {
                GradientStop { position: 0; color: Theme.accentBottom }
                GradientStop { position: 1; color: Theme.tileBlue }
            }
        }
    }

    handle: OdSurface {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: Theme.space5
        height: Theme.space5
        radius: width / 2
        lift: 2
        topColor: Theme.streamTitle  // 深浅色都是白瓷钮，和蓝轨道对得上
        bottomColor: Theme.streamGrooveTop
        border.width: root.activeFocus ? Theme.space1 / 2 : 1
        border.color: root.activeFocus ? Theme.focus : Theme.keyEdge
        scale: root.pressed ? 1.12 : 1
        Behavior on scale { NumberAnimation { duration: Theme.durationFast; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve } }
    }
}
