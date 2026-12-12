// 检查器顶上的大图（原型 .hero）：按电脑形态画的渲染图（台式机、笔记本、Mac mini、iMac，形状在 art.js），
// 后面一团按状态着色的光（直连 / 本机蓝、中继橙、异常红、离线和没开放灰），指针在检查器里移动时大图跟着倾斜。
// 换设备时淡入上浮（motion.inspector）。纯装饰：读屏只念检查器里的名字和状态。
import QtQuick
import QtQuick.Shapes
import QtQuick.Effects
import meridiandesk.theme
import "art.js" as Art

Item {
    id: root

    /// desktop / laptop / mini / imac
    property string formFactor: "desktop"
    /// 光的颜色
    property color glow: Theme.glow
    /// 指针在检查器里的位置（-0.5～0.5，0 是正中），倾斜用；指针不在里面时为 0
    property real tiltX: 0
    /// 同 tiltX，竖直方向
    property real tiltY: 0

    // art.js 的坐标范围（原型 viewBox 240×160）
    readonly property real artWidth: 240
    readonly property real artHeight: 160

    implicitHeight: Theme.sizeHero
    Accessible.ignored: true

    Shape {  // 光：一团从中间往外淡掉的椭圆（原型是 blur(40px) 的椭圆，这里用径向渐变画圆再压扁）
        id: halo
        readonly property real r: width / 2
        // 原型椭圆 220×120 再模糊 40 像素，光大约铺到 300 宽，比设备宽一圈；中心比设备中心低 8
        width: Theme.sizeHeroDevice * 1.4
        height: width
        anchors.centerIn: parent
        anchors.verticalCenterOffset: Theme.space2
        transform: Scale { origin.y: halo.r; yScale: 0.55 }
        opacity: 0.55
        ShapePath {
            strokeColor: "transparent"
            fillGradient: RadialGradient {
                centerX: halo.r; centerY: halo.r; centerRadius: halo.r
                focalX: halo.r; focalY: halo.r
                GradientStop { position: 0; color: root.glow }
                GradientStop { position: 0.5; color: Qt.alpha(root.glow, root.glow.a * 0.5) }
                GradientStop { position: 1; color: "transparent" }
            }
            PathAngleArc { centerX: halo.r; centerY: halo.r; radiusX: halo.r; radiusY: halo.r; sweepAngle: 360 }
        }
    }

    Item {
        id: device
        width: Theme.sizeHeroDevice
        height: width * root.artHeight / root.artWidth
        anchors.centerIn: parent
        transform: [
            Rotation { origin.x: device.width / 2; origin.y: device.height / 2; axis { x: 0; y: 1; z: 0 } angle: root.tiltX * 14 },
            Rotation { origin.x: device.width / 2; origin.y: device.height / 2; axis { x: 1; y: 0; z: 0 } angle: -root.tiltY * 10 }
        ]
        layer.enabled: true
        layer.effect: MultiEffect {  // 原型 drop-shadow(0 22px 26px)
            shadowEnabled: true
            shadowColor: Theme.artShadow
            shadowVerticalOffset: Theme.space5 + 2
            shadowBlur: 1
            blurMax: Theme.space8
        }

        Item {
            width: root.artWidth
            height: root.artHeight
            scale: device.width / root.artWidth
            transformOrigin: Item.TopLeft
            Repeater {
                model: Art.parts[root.formFactor] || Art.parts.desktop
                delegate: Shape {
                    id: part
                    /// art.js 里的一块形状：{ d, color, grad, box }
                    required property var modelData
                    readonly property var box: modelData.box || [0, 0, 0, 0]
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: "transparent"
                        fillColor: part.modelData.color ? Theme[part.modelData.color] : "transparent"
                        fillGradient: part.modelData.grad === "scr" ? screen : part.modelData.grad === "alu" ? aluminium : null
                        PathSvg { path: part.modelData.d }
                    }
                    LinearGradient {  // 屏幕：左上蓝 → 右下粉
                        id: screen
                        x1: part.box[0]; y1: part.box[1]; x2: part.box[2]; y2: part.box[3]
                        GradientStop { position: 0; color: Theme.artScreen1 }
                        GradientStop { position: 0.55; color: Theme.artScreen2 }
                        GradientStop { position: 1; color: Theme.artScreen3 }
                    }
                    LinearGradient {  // 铝：上亮下暗
                        id: aluminium
                        x1: part.box[0]; y1: part.box[1]; x2: part.box[2]; y2: part.box[3]
                        GradientStop { position: 0; color: Theme.artAluTop }
                        GradientStop { position: 1; color: Theme.artAluBottom }
                    }
                }
            }
        }
    }

    Behavior on tiltX { NumberAnimation { duration: Theme.durationSwap; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve } }
    Behavior on tiltY { NumberAnimation { duration: Theme.durationSwap; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve } }
}
