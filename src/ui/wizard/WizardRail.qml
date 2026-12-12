// 首次向导左栏（design.md 3b WizardPage；原型 .wiz-side）：标志和四步。
// 2026-12-10 起换步有动效：选中底色滑到当前步（和主侧栏同一条弹簧曲线），步与步之间的竖线做完一步就变绿，
// 当前步的圆点轻轻放大。系统关了动画（reducedMotion）时直接跳到位。
import QtQuick
import meridiandesk.theme

Rectangle {
    id: rail

    /// 当前第几步：0 欢迎、1 登录组网、2 允许被控、3 完成
    property int step: 0
    /// 各步名字
    property var names: []

    readonly property int pitch: Theme.sizeButtonHeight + Theme.space3
    color: Theme.sidebar
    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.hairline }

    Row {
        id: brand
        x: Theme.space5 + 2
        y: Theme.space8 - 2
        spacing: Theme.space2 + 2
        Image {
            width: Theme.sizeLogo
            height: width
            sourceSize: Qt.size(width * 2, height * 2)
            source: "qrc:/meridiandesk/meridian.svg"
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Meridian Desk")
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontTitle3 + 1
            font.weight: Theme.weightSemibold
        }
    }

    Item {
        id: list
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: brand.bottom
        anchors.topMargin: Theme.space8
        anchors.leftMargin: Theme.space3
        anchors.rightMargin: Theme.space3
        height: rail.pitch * rail.names.length

        Rectangle {  // 选中底色：滑到当前步
            width: parent.width
            height: Theme.sizeButtonHeight
            y: rail.step * rail.pitch
            radius: Theme.radiusButton
            color: Theme.sidebarSelection
            Behavior on y {
                NumberAnimation {
                    duration: reducedMotion ? 0 : Theme.durationSelect
                    easing.type: Easing.BezierSpline
                    easing.bezierCurve: Theme.springCurve
                }
            }
        }

        Repeater {  // 步与步之间的竖线：做完的变绿
            model: Math.max(0, rail.names.length - 1)
            delegate: Rectangle {
                /// 第几个（Repeater 给的序号）
                required property int index
                x: Theme.space3 + Theme.sizeStepDot / 2 - width / 2
                y: index * rail.pitch + (Theme.sizeButtonHeight + Theme.sizeStepDot) / 2 + Theme.space1
                width: Theme.sizeWaitbar / 2
                height: rail.pitch - Theme.sizeStepDot - Theme.space1 * 2
                radius: width / 2
                color: index < rail.step ? Theme.green : Theme.hairline
                Behavior on color { ColorAnimation { duration: reducedMotion ? 0 : Theme.durationBase } }
            }
        }

        Repeater {
            model: rail.names
            delegate: Item {
                id: row
                /// 这一项的内容（Repeater 给的）
                required property string modelData
                /// 第几个（Repeater 给的序号）
                required property int index
                readonly property bool done: index < rail.step
                readonly property bool current: index === rail.step
                y: index * rail.pitch
                width: list.width
                height: Theme.sizeButtonHeight

                Rectangle {
                    id: dot
                    x: Theme.space3
                    anchors.verticalCenter: parent.verticalCenter
                    width: Theme.sizeStepDot
                    height: width
                    radius: width / 2
                    color: row.done ? Theme.green : row.current ? Theme.accent : "transparent"
                    border.width: row.done || row.current ? 0 : 1
                    border.color: Theme.text3
                    scale: row.current ? 1.12 : 1
                    Behavior on color { ColorAnimation { duration: reducedMotion ? 0 : Theme.durationFast } }
                    Behavior on scale {
                        NumberAnimation {
                            duration: reducedMotion ? 0 : Theme.durationSelect
                            easing.type: Easing.OutBack
                        }
                    }
                    Text {
                        anchors.centerIn: parent
                        text: row.done ? "✓" : row.index + 1
                        color: row.done || row.current ? Theme.textOnAccent : Theme.text2
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontCaption
                        font.weight: Theme.weightSemibold
                    }
                }
                Text {
                    anchors.left: dot.right
                    anchors.leftMargin: Theme.space3
                    anchors.verticalCenter: parent.verticalCenter
                    text: row.modelData
                    color: row.current ? Theme.text1 : Theme.text2
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody + 1
                    font.weight: row.current ? Theme.weightSemibold : Theme.weightRegular
                }
            }
        }
    }
}
