// 控制别的电脑时、画面出来前的等待页（R-005、R-007；2026-12-11 用户要求不用 moonlight 的转圈和英文阶段字）。
// StreamSegue 负责开流，这一页只管画：本机和那台电脑之间一条“经线”，光点沿线流过去；开流每进一步线往前亮一段，接通变绿。黑底和随后的画面同色。
import QtQuick
import meridiandesk.theme
import meridiandesk.app
import "../base"
import "../base/icons.js" as Icons

Rectangle {
    id: root

    /// moonlight 报的当前阶段（moonlight-common-c 的 stageNames 原文，比如 "RTSP handshake"）；还没开始时为空
    property string stage
    /// 转圈动画可以跑了（moonlight 初始化解码器时不能有动画，见 StreamSegue）
    property bool running: true

    // moonlight-common-c Connection.c 的阶段顺序：1～4 准备、5～7 协商、8～11 接通
    readonly property var stages: ["platform initialization", "name resolution", "audio stream initialization",
        "RTSP handshake", "control stream initialization", "video stream initialization", "input stream initialization",
        "control stream establishment", "video stream establishment", "audio stream establishment",
        "input stream establishment"]
    readonly property int index: stages.indexOf(stage) + 1
    readonly property real progress: index / stages.length
    readonly property int phaseNo: index <= 4 ? 0 : index <= 7 ? 1 : 2
    readonly property bool moving: running && !reducedMotion

    color: Theme.streamCanvas
    /// 0 → 1 循环：光点在线上的位置、两端的呼吸圈
    property real flow: 0
    NumberAnimation on flow {
        from: 0
        to: 1
        duration: Theme.durationHop
        loops: Animation.Infinite
        running: root.moving
    }

    Column {
        anchors.centerIn: parent
        width: Math.min(parent.width - Theme.space8 * 2, Theme.sizeWizardStage)
        spacing: Theme.space8

        // 本机 —— 经线 —— 那台电脑
        Item {
            id: link
            width: parent.width
            height: Theme.sizeWizardHero
            readonly property real node: Theme.sizeWizardNode * 1.6
            readonly property real x0: node * 1.5  // 线从圆边起、到圆边止，不穿过半透明的圆
            readonly property real x1: width - node * 1.5
            readonly property color tint: root.index === root.stages.length ? Theme.streamGreen : Theme.accent

            Rectangle {  // 整条线的底
                x: link.x0
                width: link.x1 - link.x0
                height: 1
                anchors.verticalCenter: parent.verticalCenter
                color: Theme.streamSpinTrack
            }
            Rectangle {  // 已走过的阶段
                x: link.x0
                width: (link.x1 - link.x0) * root.progress
                height: Theme.space1 / 2
                anchors.verticalCenter: parent.verticalCenter
                color: link.tint
                Behavior on width { NumberAnimation { duration: Theme.durationBase; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve } }
            }
            Repeater {  // 三颗错开的光点，从本机流向那台电脑
                model: root.moving ? 3 : 0
                Rectangle {
                    /// 第几颗光点（错开三分之一圈）
                    required property int index
                    /// 这颗光点在线上的位置 0～1
                    readonly property real t: (root.flow + index / 3) % 1
                    width: Theme.space2
                    height: width
                    radius: width / 2  // 系统关了动画时没有光点，进度照样走
                    color: Theme.streamText
                    opacity: Math.sin(t * Math.PI)
                    x: link.x0 + (link.x1 - link.x0) * t - width / 2
                    anchors.verticalCenter: parent.verticalCenter
                }
            }
            Repeater {
                model: [{ x: link.x0, glyph: Icons.laptop }, { x: link.x1, glyph: Icons.imac }]
                Item {
                    /// 这一端的位置和图标
                    required property var modelData
                    /// 0 本机、1 那台电脑
                    required property int index
                    x: modelData.x + (index === 0 ? -1 : 1) * width / 2 - width / 2
                    anchors.verticalCenter: parent.verticalCenter
                    width: link.node
                    height: width
                    Repeater {  // 背后一层层淡下去的光晕
                        model: 3
                        Rectangle {
                            /// 第几层，越外越大越淡
                            required property int index
                            anchors.centerIn: parent
                            width: parent.width * (1.3 + 0.35 * index)
                            height: width
                            radius: width / 2
                            color: Theme.streamGlow
                            opacity: 0.7 - 0.2 * index
                        }
                    }
                    Rectangle {  // 呼吸圈：那台电脑一端在等，接通前一直扩散
                        anchors.centerIn: parent
                        width: parent.width * (1 + 0.5 * root.flow)
                        height: width
                        radius: width / 2
                        color: "transparent"
                        border.width: 1
                        border.color: link.tint
                        opacity: root.moving && index === 1 ? 1 - root.flow : 0
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: width / 2
                        color: Theme.streamButton
                        border.width: 1
                        border.color: index === 0 || root.index === root.stages.length ? link.tint : Theme.streamSpinTrack
                    }
                    OdIcon {
                        anchors.centerIn: parent
                        width: Theme.sizeIconGlyph * 1.3
                        viewSize: Theme.sizeIconGlyph
                        path: parent.modelData.glyph
                        color: Theme.streamText
                    }
                }
            }
        }

        Column {
            width: parent.width
            spacing: Theme.space2
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: qsTr("正在连接 %1").arg(SessionModel.deviceName)
                color: Theme.streamText
                elide: Text.ElideMiddle
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontTitle1 + Theme.space1
                font.weight: Theme.weightSemibold
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: [qsTr("正在准备画面和声音"), qsTr("正在和那台电脑商量画质"), qsTr("正在接通，画面马上出来")][root.phaseNo]
                color: Theme.streamText
                opacity: 0.7
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody + 1
            }
        }

        Row {  // 三段进度：准备、协商、接通
            anchors.horizontalCenter: parent.horizontalCenter
            spacing: Theme.space3
            Repeater {
                model: [qsTr("准备"), qsTr("协商"), qsTr("接通")]
                Column {
                    /// 这一段的名字
                    required property string modelData
                    /// 第几段
                    required property int index
                    spacing: Theme.space1
                    Rectangle {
                        width: Theme.sizeWizardNode
                        height: Theme.space1
                        color: index < root.phaseNo || root.index === root.stages.length ? link.tint
                             : index === root.phaseNo && root.index > 0 ? Theme.streamText : Theme.streamSpinTrack
                        Behavior on color { ColorAnimation { duration: Theme.durationFast } }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: parent.modelData
                        color: Theme.streamText
                        opacity: index <= root.phaseNo ? 0.8 : 0.4
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontCaption
                    }
                }
            }
        }
    }
    Text {
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.space8
        anchors.horizontalCenter: parent.horizontalCenter
        text: qsTr("按 Ctrl+Alt+Shift+Q 可以随时断开")
        color: Theme.streamText
        opacity: 0.45
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
    }
}
