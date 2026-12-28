// 设计系统基础组件：开关（「允许被控」「接着电源时不睡眠」）。样子照 styleguide.html 的 macOS 开关：开时绿色轨道。
// 只发 toggled 信号、不自己改 checked：开关的真值在组网服务，视图模型改成功后再推回来（docs/standards/frontend.md）。
import QtQuick
import meridiandesk.theme

OdGroove {
    id: root

    /// 是否打开（由视图模型给）
    property bool checked: false
    /// 读屏软件念的名字（开关旁边那行字）
    property string accessibleName
    /// 用户点了，要变成 on
    signal toggled(bool on)

    implicitWidth: Theme.space10
    implicitHeight: Theme.space6
    radius: Theme.radiusPill
    topColor: checked ? Qt.darker(Theme.switchOn, 1.28) : Theme.grooveTop
    bottomColor: checked ? Theme.switchOn : Theme.grooveBottom
    opacity: enabled ? 1 : 0.5
    border.width: activeFocus ? Theme.space1 / 2 : 0
    border.color: Theme.focus
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: accessibleName
    Accessible.checkable: true
    Accessible.checked: checked
    Accessible.onToggleAction: if (enabled) root.toggled(!checked)
    Accessible.onPressAction: if (enabled) root.toggled(!checked)
    Keys.onSpacePressed: if (enabled) root.toggled(!checked)

    Behavior on topColor { ColorAnimation { duration: Theme.durationFast } }
    Behavior on bottomColor { ColorAnimation { duration: Theme.durationFast } }

    OdSurface {
        id: knob
        lift: 2
        topColor: Theme.streamText  // 圆钮深浅色都是白的：深色模式下用按键的灰，开着也像关着
        bottomColor: Theme.dark ? Theme.streamText : Theme.keyBottom
        edgeColor: Theme.dark ? "transparent" : Theme.keyEdge
        width: root.height - Theme.space1
        height: width
        radius: width / 2
        y: Theme.space1 / 2
        x: root.checked ? root.width - width - Theme.space1 / 2 : Theme.space1 / 2
        Behavior on x { NumberAnimation { duration: Theme.durationFast; easing.type: Easing.OutCubic } }
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: {
            root.forceActiveFocus()
            root.toggled(!root.checked)
        }
    }
}
