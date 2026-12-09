// 设计系统基础组件：单行输入框（内置 VNC 查看器的账号、密码）。样子同搜索框（高 28、圆角 8，styleguide.html），去掉放大镜。
import QtQuick
import onedesk.theme

Rectangle {
    id: root

    /// 框里的字
    property alias text: input.text
    /// 没输入时的提示，也是读屏软件念的名字
    property string placeholder
    /// 当密码框用：显示成圆点，且不进输入法（输入法会记录输入）
    property bool password: false
    /// 在框里按了回车
    signal accepted()

    implicitHeight: Theme.sizeControlHeight
    implicitWidth: Theme.sizeSidebar
    radius: Theme.radiusControl
    color: Theme.field
    border.width: input.activeFocus ? Theme.space1 / 2 : 0
    border.color: Theme.focus
    // Qt 在 Windows 上不把密码框自己的名字、说明交给读屏（K-08b 实测 UI Automation 里都为空），外框做成带名字的组，进框时读屏先念组名
    Accessible.role: Accessible.Grouping
    Accessible.name: root.placeholder

    function focusInput() { input.forceActiveFocus() }

    TextInput {
        id: input
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.leftMargin: Theme.space2
        anchors.rightMargin: Theme.space2
        anchors.verticalCenter: parent.verticalCenter
        clip: true
        color: Theme.text1
        selectionColor: Theme.selection
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        echoMode: root.password ? TextInput.Password : TextInput.Normal
        inputMethodHints: root.password ? (Qt.ImhHiddenText | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText) : Qt.ImhNoAutoUppercase
        activeFocusOnTab: true
        Accessible.role: Accessible.EditableText
        Accessible.name: root.placeholder
        onAccepted: root.accepted()

        Text {
            anchors.fill: parent
            visible: !input.text && !input.activeFocus
            text: root.placeholder
            color: Theme.text3
            font: input.font
            verticalAlignment: Text.AlignVCenter
        }
    }
}
