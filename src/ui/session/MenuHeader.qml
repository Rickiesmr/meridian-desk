// 控制中心菜单的头（R-046；用户 2026-12-28 要“深层的东西”）：玻璃面板上开一扇凹进去的窗，里面是正在控制的那台电脑
// 和背后的子午环（Blender 渲染），左边写名字、连接状态、剪贴板。静止的画：菜单浮在视频上，一直重画会和视频抢显卡。
import QtQuick
import meridiandesk.theme
import "../base"

OdGroove {
    id: root

    /// 那台电脑的名字
    property string deviceName
    /// 它长什么样：desktop / laptop / mini / imac；不知道时按台式机画
    property string formFactor
    /// 连接方式：direct / relay
    property string linkKind
    /// 延迟毫秒
    property int latencyMs

    glass: true
    height: Theme.sizeMenuHeader
    radius: Theme.radiusButton

    Item {
        anchors.fill: parent
        anchors.margins: 1
        clip: true
        OdArt {
            name: "rings"
            width: Theme.sizeHeroRings
            height: width
            anchors.horizontalCenter: device.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            opacity: 0.55
        }
        OdArt {
            id: device
            name: root.formFactor || "desktop"
            height: parent.height * 0.86
            width: height * 1.5  // 出图是 3:2
            anchors.right: parent.right
            anchors.rightMargin: -Theme.space4  // 图两边是留给影子的空白，让出来给名字
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    Column {
        x: Theme.space3
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - device.width + Theme.space2
        spacing: Theme.space2
        Text {
            width: parent.width
            text: root.deviceName
            wrapMode: Text.WrapAnywhere  // 电脑名常是 DESKTOP-A1B2C3D 这种一长串，折成两行比截断好认
            maximumLineCount: 2
            elide: Text.ElideRight
            color: Theme.streamText
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: Theme.weightSemibold
        }
        OdStatus {
            onGlass: true
            still: true
            kind: root.linkKind
            text: root.linkKind === "linking" ? qsTr("正在建立直连") : root.linkKind === "relay" ? qsTr("中继") : root.linkKind !== "direct" ? ""
                  : root.latencyMs > 0 ? qsTr("直连 %1 毫秒").arg(root.latencyMs) : qsTr("直连")
        }
        Text {
            text: qsTr("剪贴板同步中")
            color: Theme.streamText
            opacity: 0.65
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
        }
    }
}
