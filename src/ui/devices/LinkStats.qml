// 检查器的连接数据（原型 .stats + .spark）：三张小卡——延迟（组网服务最近一次 ping）、帧每秒和兆比特每秒（本机设置
// 的画质默认值，连上后按它开流）——数字从 0 数上来；下面是最近一分钟的延迟曲线（组网服务每 5 秒 ping 一次，
// Link.latency_samples），从左往右描出来。只在连得上（直连 / 中继）时显示。
import QtQuick
import QtQuick.Shapes
import meridiandesk.theme

Column {
    id: root

    /// 延迟（毫秒），0 是还没测到
    property int latencyMs: 0
    /// 帧每秒（画质默认值）
    property int fps: 0
    /// 兆比特每秒（画质默认值）
    property int mbps: 0
    /// 延迟采样（毫秒，旧的在前）
    property var samples: []

    spacing: Theme.space3 - Theme.space1 / 2

    Row {
        id: cards
        width: parent.width
        spacing: Theme.space2
        Repeater {
            id: rep
            model: [{ value: root.latencyMs, label: qsTr("毫秒延迟") }, { value: root.fps, label: qsTr("帧每秒") },
                    { value: root.mbps, label: qsTr("兆比特每秒") }]
            delegate: Rectangle {
                id: card
                /// 这张卡：{ value, label }
                required property var modelData
                /// 数字递增动画当前显示的值
                property real shown: 0
                width: (cards.width - cards.spacing * 2) / 3
                height: number.implicitHeight + caption.implicitHeight + Theme.space5
                radius: Theme.radiusGroup
                color: Theme.card
                border.width: 1
                border.color: Theme.hairline
                Accessible.role: Accessible.StaticText
                Accessible.name: (modelData.value || "—") + " " + modelData.label
                // 数字递增（motion.numbers）：值变了从当前显示的数接着数
                Behavior on shown { id: count; NumberAnimation { duration: Theme.durationCount; easing.type: Easing.OutCubic } }
                Component.onCompleted: restart()
                function restart() {
                    count.enabled = false
                    shown = 0
                    count.enabled = true
                    shown = Qt.binding(() => card.modelData.value)
                }
                Column {
                    anchors.left: parent.left
                    anchors.leftMargin: Theme.space3
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        id: number
                        text: card.modelData.value ? Math.round(card.shown) : "—"
                        color: Theme.text1
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontStat
                        font.weight: Theme.weightSemibold
                        font.features: { "tnum": 1 }
                    }
                    Text {
                        id: caption
                        text: card.modelData.label
                        color: Theme.text2
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontCaption - 0.5
                    }
                }
            }
        }
    }

    Item {  // 延迟曲线
        id: spark
        width: parent.width
        height: Theme.sizeSpark
        visible: root.samples.length >= 2
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("最近一分钟延迟曲线")
        readonly property real peak: Math.max(...root.samples, 1) * 1.15  // 曲线顶部留 15%
        readonly property string line: root.samples.map((v, i) => (i ? "L" : "M") + (i * width / (root.samples.length - 1)).toFixed(1)
                                                         + " " + (height - v / peak * height).toFixed(1)).join(" ")

        Item {  // 从左往右露出来，像描出来一样
            id: reveal
            height: parent.height
            clip: true
            NumberAnimation on width { id: draw; from: 0; to: spark.width; duration: Theme.durationDraw; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
            Shape {
                width: spark.width
                height: spark.height
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: "transparent"
                    fillGradient: LinearGradient {
                        x1: 0; y1: 0; x2: 0; y2: spark.height
                        GradientStop { position: 0; color: Theme.sparkFill }
                        GradientStop { position: 1; color: "transparent" }
                    }
                    PathSvg { path: spark.line ? spark.line + ` L${spark.width} ${spark.height} L0 ${spark.height} Z` : "" }
                }
                ShapePath {
                    strokeColor: Theme.accent
                    strokeWidth: 1.6
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    PathSvg { path: spark.line }
                }
            }
        }
    }

    /// 换了一台设备：数字从 0 重新数、曲线重新描（DeviceInspector 调）
    function replay() {
        draw.restart()
        for (let i = 0; i < rep.count; i++)
            rep.itemAt(i).restart()
    }
}
