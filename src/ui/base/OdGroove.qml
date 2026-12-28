// 设计系统基础组件：凹槽，凡是“低下去一层”的东西都用它（开关和滑块的轨道、分段控件、输入框、下拉框、标题栏上的状态槽）。
// 和 OdSurface 相反：光从上面来，所以上沿是暗的、下沿有一道亮边。
import QtQuick
import meridiandesk.theme

Rectangle {
    id: root

    /// 刻在远程画面上的深色玻璃里，不跟系统深浅色
    property bool glass: false
    /// 上沿的暗处
    property color topColor: glass ? Theme.glassGrooveTop : Theme.grooveTop
    /// 槽底
    property color bottomColor: glass ? Theme.glassGrooveBottom : Theme.grooveBottom
    /// 下沿的亮边
    property color lipColor: glass ? Theme.streamButton : Theme.sheen

    radius: Theme.radiusControl
    gradient: Gradient {
        GradientStop { position: 0; color: root.topColor }
        GradientStop { position: 0.4; color: root.bottomColor }
        GradientStop { position: 1; color: root.bottomColor }
    }

    Rectangle {
        z: -1
        x: root.radius / 2
        y: parent.height
        width: parent.width - x * 2
        height: 1
        color: root.lipColor
    }
}
