// 本机设置「iPhone 配对」（design.md 3b PairingPinBox；原型 renderSettings 的 iPhone 配对节；R-019，K-11）。
// 输入 iPhone 上 Moonlight 显示的 4 位 PIN，下面列出已配对的 iPhone，每部可以取消配对（先在下面展开确认，和兜底的确认一样）。
// 组网服务只把本机主人自己的 iPhone 的配对请求推到这里（别人的直接拒绝），所以有 iPhone 在等时写出它的名字。
import QtQuick
import meridiandesk.theme
import "../base"
import "../base/icons.js" as Icons

Column {
    id: box

    /// HostModel：paired、pinAskName、pinBusy、pinMessage、pinOk、submitPin、unpair、clearPinMessage
    property var host

    width: parent ? parent.width : 0

    Item {
        width: parent.width
        height: entry.implicitHeight + Theme.space3 + Theme.space2

        Rectangle {
            id: tileBox
            width: Theme.sizeTileIcon
            height: width
            radius: Theme.radiusControl - 1
            color: Theme.tileGreen
            anchors.left: parent.left
            anchors.top: entry.top
            OdIcon {
                anchors.centerIn: parent
                width: Theme.sizeNavIcon
                height: width
                strokeWidth: 1.5
                color: Theme.textOnAccent
                path: Icons.phone
            }
        }

        Column {
            id: entry
            anchors.left: tileBox.right
            anchors.leftMargin: Theme.space3
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: Theme.space1 / 2

            Label { text: qsTr("输入配对 PIN"); color: Theme.text1; font.pixelSize: Theme.fontBody }
            Label {
                text: qsTr("在 iPhone 的 Moonlight 里添加这台电脑，它会显示 4 位 PIN，在这里输入。只有你本人能在这台电脑上输入。")
                color: Theme.text2
                font.pixelSize: Theme.fontCaption
            }
            Label {
                visible: box.host.pinAskName !== ""
                text: qsTr("「%1」在等你输入 PIN").arg(box.host.pinAskName)
                color: Theme.accent
                font.pixelSize: Theme.fontCaption
            }
            Row {
                topPadding: Theme.space1
                spacing: Theme.space2
                OdTextField {
                    id: pin
                    width: Theme.sizePinField
                    placeholder: qsTr("配对 PIN")
                    digits: true
                    invalid: box.host.pinMessage !== "" && !box.host.pinOk
                    validator: RegularExpressionValidator { regularExpression: /\d{0,4}/ }
                    onAccepted: box.host.submitPin(pin.text)
                    onEdited: box.host.clearPinMessage()
                }
                OdButton {
                    text: qsTr("配对")
                    kind: "primary"
                    small: true
                    loading: box.host.pinBusy
                    onClicked: box.host.submitPin(pin.text)
                }
            }
            Label {
                visible: box.host.pinMessage !== ""
                text: box.host.pinMessage
                color: box.host.pinOk ? Theme.green : Theme.red
                font.pixelSize: Theme.fontCaption
                Accessible.role: Accessible.AlertMessage
            }
        }
    }

    Connections {
        target: box.host
        function onPinChanged() {
            if (box.host.pinOk)
                pin.text = ""
        }
    }

    Repeater {
        model: box.host.paired
        delegate: Column {
            id: phoneRow
            /// 一部已配对的 iPhone：{id, name, pairedAt}
            required property var modelData
            width: box.width

            Item {
                width: parent.width
                height: texts.implicitHeight + Theme.space3 + Theme.space2
                Column {
                    id: texts
                    anchors.left: parent.left
                    anchors.right: unpairButton.left
                    anchors.rightMargin: Theme.space4
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: Theme.space1 / 2
                    Label { text: phoneRow.modelData.name; color: Theme.text1; font.pixelSize: Theme.fontBody }
                    Label {
                        text: qsTr("%1 配对。它连进来时提示条照常显示。").arg(phoneRow.modelData.pairedAt)
                        color: Theme.text2
                        font.pixelSize: Theme.fontCaption
                    }
                }
                OdButton {
                    id: unpairButton
                    text: qsTr("取消配对")
                    accessibleName: qsTr("取消和「%1」的配对").arg(phoneRow.modelData.name)  // 读屏分得清是哪一部，也和下面确认里的“取消配对”分开
                    kind: "danger"
                    small: true
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    onClicked: confirm.visible = !confirm.visible
                }
            }
            OdCallout {
                id: confirm
                visible: false
                width: parent.width
                tone: Theme.red
                title: qsTr("取消和「%1」的配对？").arg(phoneRow.modelData.name)
                body: qsTr("取消后它要重新输入 PIN 才能连这台电脑。")
                linkText: qsTr("取消配对")
                onLinkActivated: {
                    confirm.visible = false
                    box.host.unpair(phoneRow.modelData.id)
                }
            }
        }
    }

    // 说明文字（原型 .li .t / .d）
    component Label: Text {
        width: parent.width
        wrapMode: Text.Wrap
        font.family: Theme.fontFamily
    }
}
