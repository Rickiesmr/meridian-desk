// 设计系统基础组件：勾选框（原型 .ask .chk：15 像素方框 + 一行字，整行都能点）。第一处用在允许弹窗的“总是允许此人”（K-06）。
// 和 OdSwitch 不同，勾选框的真值就在界面上（点“允许”时才一起交给组网服务），所以自己改 checked。只依赖 Theme。
import QtQuick
import meridiandesk.theme
import "icons.js" as Icons

Item {
    id: root

    /// 是否勾上
    property bool checked: false
    /// 旁边那行字
    property string text

    implicitWidth: box.width + Theme.space2 + label.implicitWidth
    implicitHeight: Math.max(box.height, label.implicitHeight)
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checkable: true
    Accessible.checked: checked
    Accessible.onToggleAction: root.checked = !root.checked
    Accessible.onPressAction: root.checked = !root.checked
    Keys.onSpacePressed: root.checked = !root.checked

    Rectangle {
        id: box
        width: Theme.sizeCheckbox
        height: width
        anchors.verticalCenter: parent.verticalCenter
        radius: Theme.space1
        color: root.checked ? Theme.accent : Theme.field
        border.width: root.activeFocus ? Theme.space1 / 2 : 1
        border.color: root.activeFocus ? Theme.focus : root.checked ? Theme.accent : Theme.text3  // 未勾时框要看得清（非文字元素 3:1）
        OdIcon {
            visible: root.checked
            anchors.centerIn: parent
            width: parent.width - Theme.space1
            height: width
            strokeWidth: 2
            color: Theme.textOnAccent
            path: Icons.check
        }
    }

    Text {
        id: label
        anchors.left: box.right
        anchors.leftMargin: Theme.space2
        anchors.verticalCenter: parent.verticalCenter
        text: root.text
        color: Theme.text1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }

    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: {
            root.forceActiveFocus()
            root.checked = !root.checked
        }
    }
}
