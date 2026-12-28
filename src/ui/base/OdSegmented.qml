// 设计系统基础组件：分段控件（设备列表的 全部 / 我的电脑 / 分享给我的，design-system「基础组件」）。
// 选中块滑到当前段；左右方向键切换。只发 activated，不自己改 current：当前值由用的人（视图模型）给。
import QtQuick
import meridiandesk.theme

OdGroove {
    id: root

    /// 各段：[{ value: "all", text: "全部" }, …]
    property var options: []
    /// 当前段的 value
    property string current
    /// 点了某一段
    signal activated(string value)

    readonly property int index: Math.max(0, options.findIndex(o => o.value === current))
    readonly property real segWidth: options.length ? (width - Theme.space1) / options.length : 0

    implicitHeight: Theme.sizeControlHeight
    implicitWidth: row.implicitWidth + Theme.space1
    radius: Theme.radiusControl
    border.width: activeFocus ? Theme.space1 / 2 : 0
    border.color: Theme.focus
    activeFocusOnTab: true
    Accessible.role: Accessible.PageTabList
    Keys.onLeftPressed: if (index > 0) root.activated(options[index - 1].value)
    Keys.onRightPressed: if (index < options.length - 1) root.activated(options[index + 1].value)

    OdSurface {
        id: knob
        lift: 2
        topColor: Theme.keyTop
        bottomColor: Theme.keyBottom
        edgeColor: Theme.keyEdge
        width: root.segWidth
        height: root.height - Theme.space1
        x: Theme.space1 / 2 + root.index * root.segWidth
        y: Theme.space1 / 2
        radius: Theme.radiusControl - Theme.space1 / 2
        Behavior on x { NumberAnimation { duration: Theme.durationFast; easing.type: Easing.OutCubic } }
    }

    Row {
        id: row
        x: Theme.space1 / 2
        anchors.verticalCenter: parent.verticalCenter
        Repeater {
            model: root.options
            delegate: Text {
                required property var modelData  // options 里的一段
                width: root.width > 0 ? root.segWidth : implicitWidth + Theme.space6
                horizontalAlignment: Text.AlignHCenter
                text: modelData.text
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                font.weight: modelData.value === root.current ? Theme.weightSemibold : Theme.weightRegular
                Accessible.role: Accessible.PageTab
                Accessible.name: modelData.text
                Accessible.selected: modelData.value === root.current
                Accessible.onPressAction: root.activated(modelData.value)
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: root.activated(parent.modelData.value)
                }
            }
        }
    }
}
