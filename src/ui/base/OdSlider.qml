// 设计系统基础组件：滑块（串流工具条画质面板的码率，K-04；原型 prototype/index.html 的码率滑条）。
// 用 Qt Quick Controls 的 Slider 拿键盘操作和读屏，外观只用 Theme 令牌：细轨道、走过的部分是强调色、白色圆钮。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme

Slider {
    id: root

    /// 读屏念的名字（“码率”）
    property string label

    implicitHeight: Theme.sizeControlHeight
    implicitWidth: Theme.sizeInspector / 2
    activeFocusOnTab: true
    Accessible.name: label

    background: Rectangle {
        x: root.leftPadding
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: root.availableWidth
        height: Theme.space1
        radius: Theme.radiusPill
        color: Theme.track

        Rectangle {
            width: root.visualPosition * parent.width
            height: parent.height
            radius: Theme.radiusPill
            color: Theme.accent
        }
    }

    handle: Rectangle {
        x: root.leftPadding + root.visualPosition * (root.availableWidth - width)
        y: root.topPadding + root.availableHeight / 2 - height / 2
        width: Theme.space5
        height: Theme.space5
        radius: Theme.radiusPill
        color: Theme.segKnob
        border.width: root.activeFocus ? Theme.space1 / 2 : 1
        border.color: root.activeFocus ? Theme.focus : Theme.hairline
    }
}
