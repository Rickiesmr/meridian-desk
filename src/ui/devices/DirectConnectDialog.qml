// 设备页「用连接码连接」的小窗（R-036 公网直连，docs/adr/0002-公网直连.md）。
// 对方不在你的组网里时用：对方在分享管理页打开「公网直连」，把连接码和 PIN 发给你，填进来点「连接」。
// 之后和点列表里的电脑一样：设备页底部的等待卡显示“等待对方允许”、被拒原因（PIN 不对、连不上、证书对不上）。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import "../base"

Popup {
    id: root

    /// 点了「连接」：连接码和 PIN（都已去掉首尾空白）
    signal connectRequested(string code, string pin)

    parent: Overlay.overlay
    anchors.centerIn: parent
    width: Theme.sizeInspector + Theme.space8
    modal: true
    focus: true
    padding: Theme.space5
    closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

    onOpened: {
        code.text = ""
        pin.text = ""
        code.forceActiveFocus()
    }

    function submit() {
        if (code.text.trim() === "" || pin.text.trim() === "") {
            return
        }
        root.connectRequested(code.text.trim(), pin.text.trim())
        root.close()
    }

    background: Rectangle {
        radius: Theme.radiusGroup
        color: Theme.windowSolid
        border.width: 1
        border.color: Theme.hairline
    }

    contentItem: Column {
        spacing: Theme.space3
        Accessible.role: Accessible.Dialog
        Accessible.name: heading.text

        Text {
            id: heading
            text: qsTr("用连接码连接")
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontTitle3
            font.weight: Theme.weightSemibold
            Accessible.role: Accessible.Heading
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: qsTr("连不在你组网里的电脑：请对方在「分享管理」里打开「公网直连」，把连接码和 PIN 发给你。两边都要有公网 IPv6。")
            color: Theme.text2
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
        OdTextField {
            id: code
            width: parent.width
            placeholder: qsTr("连接码（MD1- 开头）")
            onAccepted: pin.forceActiveFocus()
        }
        OdTextField {
            id: pin
            width: parent.width
            placeholder: qsTr("PIN（6 位数字）")
            digits: true
            validator: RegularExpressionValidator { regularExpression: /[0-9]{0,6}/ }
            onAccepted: root.submit()
        }
        Row {
            anchors.right: parent.right
            spacing: Theme.space2
            OdButton {
                text: qsTr("取消")
                onClicked: root.close()
            }
            OdButton {
                kind: "primary"
                text: qsTr("连接")
                onClicked: root.submit()
            }
        }
    }
}
