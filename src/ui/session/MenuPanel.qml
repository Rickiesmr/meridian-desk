// 控制中心里展开的那张卡片（R-046）：画质或显示器。右边伸出一个小尖角指着所属的那一行。
// 用户 2026-12-29：“选项应该对应每个菜单的”——原来固定在左上角，看不出是哪一行的。摆在哪由 ControlMenu 算。
import QtQuick
import meridiandesk.theme

MenuCard {
    id: root

    /// 显示哪一张："quality" 或 "display"
    property string panel
    /// SessionModel；测试里是同样属性的替身
    property var session
    /// 对方的显示器清单
    property var displays: []
    /// 正在看的那块
    property var current: ({})
    /// 尖角的中心在卡片里多高
    property real pointerY
    /// 选好了，整个菜单该收了
    signal closeRequested()

    width: Theme.sizeInspector
    height: (panel === "display" ? display.implicitHeight : quality.implicitHeight) + Theme.space4 * 2

    Rectangle {  // 尖角：转了 45 度的方块，垫在卡片下面只露出右半边；颜色取卡片在这个高度的颜色，接上看不出缝
        objectName: "pointer"
        z: -1
        width: Theme.space3 - 1
        height: width
        rotation: 45
        x: root.width - width / 2 - 1
        y: Math.max(root.radius, Math.min(root.height - root.radius, root.pointerY)) - height / 2
        color: root.bottomColor
        Rectangle {  // 卡片上亮下暗：越靠上盖得越实
            anchors.fill: parent
            color: root.topColor
            opacity: Math.max(0, Math.min(1, 1 - root.pointerY / root.height))
        }
        Rectangle { anchors.fill: parent; color: "transparent"; border.width: 1; border.color: root.edgeColor }
    }

    QualityPanel {
        id: quality
        visible: root.panel === "quality"
        anchors.fill: parent
        anchors.margins: Theme.space4
        quality: root.session ? root.session.quality : ({})
        liveBitrateKbps: root.session ? root.session.liveBitrateKbps : 0
        nativeRes: root.current.width > 0 ? root.current.width + "x" + root.current.height : ""
        onApplied: (w, h, fps, kbps) => {
            root.closeRequested()
            root.session.changeQuality(w, h, fps, kbps)
        }
    }
    DisplayMenu {
        id: display
        visible: root.panel === "display"
        anchors.fill: parent
        anchors.margins: Theme.space4
        displays: root.displays
        currentDisplay: root.session ? root.session.currentDisplay : 0
        scaleBusy: root.session ? root.session.scaleBusy : false
        onPicked: index => {
            root.closeRequested()
            root.session.switchDisplay(index)
        }
        onScalePicked: step => root.session.setDisplayScale(root.current.index, step)  // 不收：要看着新的一档打上勾
    }
}
