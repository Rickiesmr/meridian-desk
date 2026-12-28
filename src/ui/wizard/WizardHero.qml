// 首次向导每一步上方的主图（design.md 3b WizardSteps；R-002、R-003）。2026-12-10 用户嫌向导“挤、空、没动效”后加：
// 欢迎是标志外光环扩散；登录组网 / 允许被控是三台电脑连成网，数据点沿连线流动（登录时从组网流出，允许被控时流进
// 这台），连通后变绿；完成是对勾弹出。系统关了动画（reducedMotion）时只画静态图。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Item {
    id: hero

    /// 第几步：0 欢迎、1 登录组网、2 允许被控、3 完成
    property int step: 0
    /// 连线上有数据点在走（等浏览器登录、允许被控打开时）
    property bool flowing: false
    /// 已连通：连线和数据点变绿
    property bool linked: false

    implicitHeight: Theme.sizeWizardHero
    readonly property bool moving: !reducedMotion && hero.visible
    readonly property real centerSize: Theme.sizeWizardNode * 1.6

    /// 0 → 1 循环的动画相位，圈的扩散和数据点的位置都从它算
    property real phase: 0
    NumberAnimation on phase {
        from: 0
        to: 1
        duration: hero.step === 0 ? Theme.durationBreathe : Theme.durationHop
        loops: Animation.Infinite
        running: hero.moving && (hero.step === 0 || hero.flowing)
    }

    // 第 0 步：标志 + 两圈错开扩散的光环
    Item {
        anchors.centerIn: parent
        width: Theme.sizeWizardHero
        height: width
        visible: hero.step === 0
        Repeater {
            model: hero.moving ? 2 : 0
            delegate: Rectangle {
                /// 第几个（Repeater 给的序号）
                required property int index
                readonly property real t: (hero.phase + index / 2) % 1
                anchors.centerIn: parent
                width: logo.width
                height: width
                radius: width / 2
                color: "transparent"
                border.width: Theme.sizeWaitbar / 2
                border.color: Theme.accent
                scale: 1 + t * 0.9
                opacity: 0.4 * (1 - t)
            }
        }
        OdArt {  // 标志外面的子午环（Blender 渲染），和检查器大图是同一件东西
            name: "rings"
            anchors.centerIn: parent
            width: Theme.sizeWizardHero * 1.25
            height: width
        }
        Image {
            id: logo
            anchors.centerIn: parent
            width: Theme.sizeWizardHero * 0.44
            height: width
            sourceSize: Qt.size(width * 2, height * 2)
            source: "qrc:/meridiandesk/meridian.svg"
        }
    }

    // 第 1、2 步：左右两台你的电脑，中间是组网（第 1 步）或这台电脑（第 2 步）
    Item {
        id: net
        anchors.centerIn: parent
        width: Math.min(hero.width, Theme.sizeWizardStage * 0.72)
        height: Theme.sizeWizardHero
        visible: hero.step === 1 || hero.step === 2
        readonly property real span: width / 2 - hero.centerSize / 2 - Theme.sizeWizardNode
        Repeater {  // 两段连线，各带三个错开的数据点
            model: 2
            delegate: Item {
                id: link
                /// 第几个（Repeater 给的序号）
                required property int index
                x: index === 0 ? Theme.sizeWizardNode : net.width / 2 + hero.centerSize / 2
                y: net.height / 2
                width: net.span
                Rectangle {  // 连线
                    width: parent.width
                    height: Theme.sizeWaitbar / 2
                    anchors.verticalCenter: parent.top
                    radius: height / 2
                    color: hero.linked ? Theme.green : hero.flowing ? Theme.tintBlue : Theme.hairline
                    Behavior on color { ColorAnimation { duration: reducedMotion ? 0 : Theme.durationBase } }
                }
                Repeater {
                    model: hero.flowing && hero.moving ? 3 : 0
                    delegate: Rectangle {
                        /// 第几个（Repeater 给的序号）
                        required property int index
                        readonly property real t: (hero.phase + index / 3) % 1
                        // 允许被控：流进中间这台；登录：从中间的组网流出去
                        readonly property bool rightward: (link.index === 0) === (hero.step === 2)
                        width: Theme.sizeStatusDot
                        height: width
                        radius: width / 2
                        x: (rightward ? t : 1 - t) * (link.width - width)
                        y: -height / 2
                        color: hero.linked ? Theme.green : Theme.accent
                        opacity: Math.sin(t * Math.PI)
                    }
                }
            }
        }
        Repeater {  // 两边的电脑
            model: ["laptop", "imac"]
            delegate: Rectangle {
                /// 这一项的内容（Repeater 给的）
                required property string modelData
                /// 第几个（Repeater 给的序号）
                required property int index
                x: index === 0 ? 0 : net.width - width
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.sizeWizardNode
                height: width
                radius: width / 2
                color: Theme.card
                border.width: 1
                border.color: hero.linked ? Theme.green : Theme.hairline
                OdArt {
                    anchors.centerIn: parent
                    name: parent.modelData
                    width: Theme.sizeThumb
                }
            }
        }
        Rectangle {  // 中间：一圈脉冲 + 组网标志或这台电脑
            id: middle
            anchors.centerIn: parent
            width: hero.centerSize
            height: width
            radius: width / 2
            color: hero.step === 2 ? Theme.tintBlue : "transparent"
            Rectangle {
                anchors.fill: parent
                radius: width / 2
                color: "transparent"
                border.width: Theme.sizeWaitbar / 2
                border.color: hero.linked ? Theme.green : Theme.accent
                visible: hero.flowing && hero.moving
                scale: 1 + hero.phase * 0.45
                opacity: 0.5 * (1 - hero.phase)
            }
            Image {
                anchors.fill: parent
                visible: hero.step === 1
                sourceSize: Qt.size(width * 2, height * 2)
                source: "qrc:/meridiandesk/meridian.svg"
            }
            OdArt {
                anchors.centerIn: parent
                visible: hero.step === 2
                name: "desktop"
                width: hero.centerSize * 0.95
                height: width / 1.5  // 出图是 3:2
            }
        }
    }

    // 第 3 步：绿色对勾，进来时带回弹地放大
    Rectangle {
        id: done
        anchors.centerIn: parent
        width: Theme.sizeWizardHero * 0.62
        height: width
        radius: width / 2
        color: Theme.green
        visible: hero.step === 3
        OdIcon {
            anchors.centerIn: parent
            width: parent.width * 0.5
            viewSize: Theme.sizeNavIcon
            path: Icons.check
            color: Theme.textOnAccent
            strokeWidth: 2
        }
        onVisibleChanged: if (visible && !reducedMotion) pop.restart()
        NumberAnimation {
            id: pop
            target: done
            property: "scale"
            from: 0.4
            to: 1
            duration: Theme.durationSlow
            easing.type: Easing.OutBack
            easing.overshoot: 2.2
        }
    }
}
