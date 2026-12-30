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
        missing = ""
        code.forceActiveFocus()
    }

    /// 点「连接」时少了什么：code / pin，不缺时为空；补上就消失
    property string missing

    /// 填齐了就交出去；没填齐说缺什么，光标放过去
    function submit() {
        missing = code.text.trim() === "" ? "code" : pin.text.length < 6 ? "pin" : ""
        if (missing !== "") {
            (missing === "code" ? code : pin).forceActiveFocus()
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
        Text {
            width: parent.width
            visible: text !== ""
            text: root.missing === "code" && code.text.trim() === "" ? qsTr("先填对方发来的连接码")
                : root.missing === "pin" && pin.text.length < 6 ? qsTr("PIN 是 6 位数字，看对方「公网直连」下面那串") : ""
            color: Theme.red
            wrapMode: Text.Wrap
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
            Accessible.role: Accessible.AlertMessage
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
