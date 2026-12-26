// 文件传输窗口里只有图标的小按钮（R-047）：返回、上一级、刷新、新建文件夹，传输列表里的暂停、继续、取消。
// 指着时出名字，读屏也念名字。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import "../base"

Rectangle {
    id: root

    /// icons.js 里的图标
    property string icon
    /// 点了会怎样；提示和读屏用
    property string name
    /// 点了，或按了空格、回车
    signal clicked()

    implicitWidth: Theme.sizeControlHeight
    implicitHeight: Theme.sizeControlHeight
    radius: Theme.radiusControl
    color: area.containsMouse && enabled ? Theme.field : "transparent"
    border.width: activeFocus ? Theme.space1 / 2 : 0
    border.color: Theme.focus
    opacity: enabled ? 1 : 0.35
    activeFocusOnTab: true
    Accessible.role: Accessible.Button
    Accessible.name: name
    Accessible.onPressAction: if (enabled) root.clicked()
    Keys.onSpacePressed: root.clicked()
    Keys.onReturnPressed: root.clicked()

    ToolTip.visible: area.containsMouse
    ToolTip.delay: Theme.durationSelect
    ToolTip.text: name

    OdIcon {
        anchors.centerIn: parent
        width: Theme.sizeNavIcon
        height: width
        path: root.icon
        color: Theme.text1
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        onClicked: root.clicked()
    }
}
