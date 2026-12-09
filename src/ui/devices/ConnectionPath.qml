// 检查器里的连接路径（design.md 3b DeviceInspector → ConnectionPath；R-008）：本机到这台电脑，
// 直连画一条绿色直线，中继画一条绕过中继节点的橙色弧线并写中继区域，没有连接画灰色虚线。
// 颜色只表示状态，旁边一定有文字（design-system「体验底线」）。
import QtQuick
import onedesk.theme

Item {
    id: root

    /// direct / relay / none
    property string kind: "none"
    /// 中继区域名，如“东京”
    property string relayName
    /// 没有连接时写在线上的原因（“离线”“未开放控制”）
    property string idleText

    readonly property color tone: kind === "direct" ? Theme.green : kind === "relay" ? Theme.orange : Theme.text3
    readonly property real lineY: height - Theme.space6

    implicitHeight: Theme.space10 + Theme.space8
    Accessible.role: Accessible.StaticText
    Accessible.name: caption.text

    onKindChanged: path.requestPaint()
    onWidthChanged: path.requestPaint()
    Connections {
        target: Theme
        function onDarkChanged() { path.requestPaint() }
    }

    Canvas {
        id: path
        anchors.fill: parent
        onPaint: {
            const c = getContext("2d")
            c.reset()
            // 弧顶在中继文字下面，不压字
            const r = Theme.space1 + Theme.space1 / 2, x0 = Theme.space4, x1 = width - Theme.space4, y = root.lineY
            const top = caption.height + Theme.space2
            c.strokeStyle = root.tone
            c.lineWidth = root.kind === "none" ? 1.5 : 2
            c.setLineDash(root.kind === "none" ? [3, 6] : [])
            c.beginPath()
            if (root.kind === "relay") {
                c.moveTo(x0 + r, y)
                c.bezierCurveTo(width * 0.3, y, width * 0.35, top, width / 2, top)
                c.bezierCurveTo(width * 0.65, top, width * 0.7, y, x1 - r, y)
            } else {
                c.moveTo(x0 + r, y)
                c.lineTo(x1 - r, y)
            }
            c.stroke()
            c.setLineDash([])
            c.fillStyle = Theme.text2
            c.beginPath(); c.arc(x0, y, r, 0, Math.PI * 2); c.fill()
            c.beginPath(); c.arc(x1, y, r, 0, Math.PI * 2)
            if (root.kind === "none") { c.strokeStyle = Theme.text3; c.lineWidth = 1.5; c.stroke() } else { c.fillStyle = root.tone; c.fill() }
        }
    }

    Text {
        id: caption
        anchors.horizontalCenter: parent.horizontalCenter
        y: root.kind === "relay" ? 0 : root.lineY - height - Theme.space1
        text: root.kind === "direct" ? qsTr("点对点直连")
            : root.kind === "relay" ? (root.relayName ? qsTr("经%1中继转发").arg(root.relayName) : qsTr("经中继转发"))
            : root.idleText
        color: root.tone
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }

    Text {
        text: qsTr("本机")
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        color: Theme.text3
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
    }
    Text {
        text: qsTr("这台电脑")
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        color: Theme.text3
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
    }
}
