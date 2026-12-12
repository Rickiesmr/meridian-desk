// 设计系统基础组件：线条图标（原型里的 SVG 图标，路径在 base/icons.js）。颜色由用的地方给：导航蓝、列表跟文字色。
// 用 Shape 画而不是图片：深浅色、选中时变白都只是换颜色，放大不糊。
import QtQuick
import QtQuick.Shapes
import meridiandesk.theme

Item {
    id: root

    /// SVG 路径（icons.js 里的一个）
    property string path
    /// 路径坐标的边长（原型 viewBox：导航 16、设备 26）；图标按 width 等比缩放
    property real viewSize: Theme.sizeNavIcon
    /// 线条颜色
    property color color: Theme.text1
    /// 线宽，按 viewBox 坐标（原型 stroke-width）
    property real strokeWidth: 1.4

    implicitWidth: viewSize
    implicitHeight: viewSize

    Shape {
        width: root.viewSize
        height: root.viewSize
        scale: root.width / root.viewSize
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer

        ShapePath {
            strokeColor: root.color
            strokeWidth: root.strokeWidth
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: root.path }
        }
    }
}
