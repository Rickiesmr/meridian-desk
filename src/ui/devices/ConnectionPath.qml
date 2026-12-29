// 检查器里的连接路径（design.md 3b DeviceInspector → ConnectionPath；R-008；原型 pathSvg()）：本机到这台电脑，
// 直连是一条绿线、上面的点一直往前流，写“点对点直连”；中继是一条绕过中继节点的橙色弧线，节点是写着“东京中继”的
// 胶囊、一直轻轻放大缩小；没有连接是灰色虚线，线上写原因。颜色只表示状态，旁边一定有文字（design-system「体验底线」）。
// 坐标照原型的 320×74 画，横向按实际宽度拉伸（检查器窄时 280）。
import QtQuick
import QtQuick.Shapes
import meridiandesk.theme

Item {
    id: root

    /// direct / linking（正在建立直连）/ relay / none
    property string kind: "none"
    /// 中继区域名，如“东京”
    property string relayName
    /// 没有连接时写在线上的原因（“离线”“未开放控制”）
    property string idleText

    readonly property color tone: kind === "direct" ? Theme.green : kind === "relay" ? Theme.orange : Theme.text3
    readonly property real k: width / 320  // 原型坐标 → 实际横坐标
    readonly property real lineY: 46
    property real flow: 0  // 流动的点往前走的距离（虚线偏移）

    implicitHeight: Theme.sizePath
    Accessible.role: Accessible.StaticText
    Accessible.name: kind === "direct" ? qsTr("点对点直连") : kind === "relay" ? hopText.text : lineText.text

    NumberAnimation on flow {
        from: 0; to: -11; duration: Theme.durationFlow; loops: Animation.Infinite
        running: root.visible && root.kind !== "none"
    }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer

        ShapePath {  // 连线
            strokeColor: root.tone
            strokeWidth: root.kind === "none" ? 1.5 : 2.2
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            strokeStyle: ShapePath.DashLine
            // QML 的虚线以线宽为单位：直连、中继是原型的“2 9”流动点，没有连接是“3 6”的静止虚线
            dashPattern: root.kind === "none" ? [3 / 1.5, 6 / 1.5] : [2 / 2.2, 9 / 2.2]
            dashOffset: root.kind === "none" ? 0 : root.flow / 2.2
            PathSvg {
                path: root.kind === "relay"
                      ? `M${26 * root.k} 46 C ${90 * root.k} 46, ${110 * root.k} 14, ${160 * root.k} 14 S ${230 * root.k} 46, ${294 * root.k} 46`
                      : `M${26 * root.k} 46 H${294 * root.k}`
            }
        }
        ShapePath {  // 本机这一端
            strokeColor: "transparent"
            fillColor: Theme.text2
            PathAngleArc { centerX: 20 * root.k; centerY: root.lineY; radiusX: 6; radiusY: 6; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {  // 那台电脑这一端：连得上实心、连不上空心
            strokeColor: root.kind === "none" ? Theme.text3 : "transparent"
            strokeWidth: 1.5
            fillColor: root.kind === "none" ? "transparent" : root.tone
            PathAngleArc { centerX: 300 * root.k; centerY: root.lineY; radiusX: 6; radiusY: 6; startAngle: 0; sweepAngle: 360 }
        }
    }

    Text {  // 直连、正在建立直连、没有连接时线上的字
        id: lineText
        visible: root.kind !== "relay"
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.lineY - height - Theme.space1
        text: root.kind === "direct" ? qsTr("点对点直连") : root.kind === "linking" ? qsTr("正在建立直连") : root.idleText
        color: root.tone
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption - 1
    }

    Rectangle {  // 中继节点
        id: hop
        visible: root.kind === "relay"
        anchors.horizontalCenter: parent.horizontalCenter
        y: 2
        width: hopText.implicitWidth + Theme.space4
        height: Theme.space5 + Theme.space1 / 2
        radius: height / 2
        color: Theme.card
        border.width: 1
        border.color: Theme.orange
        SequentialAnimation on scale {
            running: hop.visible
            loops: Animation.Infinite
            NumberAnimation { to: 1.18; duration: Theme.durationHop / 2; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeCurve }
            NumberAnimation { to: 1; duration: Theme.durationHop / 2; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeCurve }
        }
        Text {
            id: hopText
            anchors.centerIn: parent
            text: root.relayName ? qsTr("%1中继").arg(root.relayName) : qsTr("中继")
            color: Theme.orange
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption - 1
        }
    }

    Text {
        text: qsTr("本机")
        x: 14 * root.k
        y: root.lineY + Theme.space3
        color: Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption - 1
    }
    Text {
        text: qsTr("这台电脑")
        x: 306 * root.k - width
        y: root.lineY + Theme.space3
        color: Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption - 1
    }
}
