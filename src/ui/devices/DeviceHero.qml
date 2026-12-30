// 检查器顶上的大图（原型 .hero；2026-12-28 换成 Blender 渲染的立体电脑，用户：“运行 Blender 做点好看的 ui 元素”）：
// 从后往前四层：按状态着色的光（直连 / 本机蓝、中继橙、异常红、离线和没开放灰）、子午环、电脑、它脚下的影子（画在图里）。
// 正在控制它、或本机正被控制时（activity）电脑换成 DeviceActivity，环上跑一道光，光的颜色跟着变。
// 指针在检查器里移动时电脑跟着倾斜，环反着动一点，看得出前后。换设备时淡入上浮。纯装饰：读屏只念名字和状态。
import QtQuick
import QtQuick.Shapes
import meridiandesk.theme
import "../base"

Item {
    id: root

    /// desktop / laptop / mini / imac
    property string formFactor: "desktop"
    /// 远程进行中：controlling 本机正在控制它 / controlled 它（本机）正被控制 / 空
    property string activity
    /// 光的颜色
    property color glow: Theme.glow
    /// 指针在检查器里的位置（-0.5～0.5，0 是正中），倾斜用；指针不在里面时为 0
    property real tiltX: 0
    /// 同 tiltX，竖直方向
    property real tiltY: 0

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

    OdArt {
        name: "rings"
        width: Theme.sizeHero  // 正好和这一块一样高：再大会被检查器的滚动区切掉上下
        height: width
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: -root.tiltX * Theme.space5
        anchors.verticalCenterOffset: -root.tiltY * Theme.space1
        opacity: Theme.dark ? 0.75 : 0.6
    }
    OdArt {  // 环上跑的光：控制别人时往外送（逆时针），被控制时反着来
        name: root.activity ? "fx-" + root.activity : ""
        visible: root.activity !== ""
        mirror: root.activity === "controlled"
        width: Theme.sizeHero
        height: width
        anchors.centerIn: parent
        anchors.horizontalCenterOffset: -root.tiltX * Theme.space5
        anchors.verticalCenterOffset: -root.tiltY * Theme.space1
        RotationAnimation on rotation {
            running: root.activity !== "" && root.visible && !reducedMotion
            loops: Animation.Infinite
            from: 0
            to: root.activity === "controlled" ? 360 : -360
            direction: RotationAnimation.Numerical
            duration: Theme.durationBreathe * 2
        }
    }
    DeviceActivity {
        id: device
        formFactor: root.formFactor
        activity: root.activity
        width: Theme.sizeHeroDevice
        height: width / 1.5  // 出图是 3:2
        anchors.centerIn: parent
        transform: [
            Rotation { origin.x: device.width / 2; origin.y: device.height / 2; axis { x: 0; y: 1; z: 0 } angle: root.tiltX * 14 },
            Rotation { origin.x: device.width / 2; origin.y: device.height / 2; axis { x: 1; y: 0; z: 0 } angle: -root.tiltY * 10 }
        ]
    }

    Behavior on tiltX { NumberAnimation { duration: Theme.durationSwap; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve } }
    Behavior on tiltY { NumberAnimation { duration: Theme.durationSwap; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve } }
}
