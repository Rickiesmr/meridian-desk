// 分享管理页的「公网直连」卡（R-036，docs/adr/0002-公网直连.md）。用户 2026-12-11：“不走 Tailscale，用公网 ipv6 直连”。
// 上一行：标题、一句说明和开关（打开同允许被控，要在电脑前且没被控制，被拒时开关弹回、下面写原因）；
// 开着时：连接码（发给对方，含本机公网地址、端口和证书指纹）和 PIN（每次连都要，「换一个」后旧的立即作废），各带「复制」；
// 开不起来时写原因（没有公网 IPv6、端口被占）；最下面是经公网直连勾过“总是允许”的人，可取消。
import QtQuick
import meridiandesk.theme
import "../base"

Rectangle {
    id: root

    /// ShareModel：direct、directPeople 和开关、换 PIN、复制
    property var shares

    readonly property var info: shares ? shares.direct : ({})
    readonly property bool on: info.on === true
    readonly property bool ready: on && (info.code || "") !== ""

    width: parent ? parent.width : 0
    height: col.implicitHeight + Theme.space4 * 2
    radius: Theme.radiusGroup
    color: Theme.card
    border.width: 1
    border.color: Theme.hairline

    component Label: Text {
        color: Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
    }

    Column {
        id: col
        x: Theme.space4
        y: Theme.space4
        width: parent.width - Theme.space4 * 2
        spacing: Theme.space3

        Item {
            width: parent.width
            height: Math.max(head.implicitHeight, sw.height)
            Column {
                id: head
                anchors.left: parent.left
                anchors.right: sw.left
                anchors.rightMargin: Theme.space4
                spacing: Theme.space1
                Text {
                    text: qsTr("公网直连")
                    color: Theme.text1
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontTitle3
                    font.weight: Theme.weightSemibold
                    Accessible.role: Accessible.Heading
                }
                Label {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: qsTr("对方不用装 Tailscale、不用登录：把连接码和 PIN 发过去，对方在设备页点「用连接码连接」填进去。两边都要有公网 IPv6。连上后你照样要点「允许」。")
                }
            }
            OdSwitch {
                id: sw
                anchors.right: parent.right
                anchors.top: parent.top
                enabled: root.shares && root.shares.loaded
                checked: root.on
                accessibleName: qsTr("公网直连")
                onToggled: on => root.shares.setDirect(on)
            }
        }

        Column {
            width: parent.width
            visible: root.ready
            spacing: Theme.space1
            Label { text: qsTr("连接码") }
            Item {
                width: parent.width
                height: Math.max(code.implicitHeight, copyCode.height)
                TextEdit {
                    id: code
                    anchors.left: parent.left
                    anchors.right: copyCode.left
                    anchors.rightMargin: Theme.space3
                    anchors.verticalCenter: parent.verticalCenter
                    readOnly: true
                    selectByMouse: true
                    wrapMode: TextEdit.WrapAnywhere
                    text: root.info.code || ""
                    color: Theme.text1
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.fontBody
                    Accessible.name: qsTr("连接码")
                }
                OdButton {
                    id: copyCode
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    small: true
                    text: qsTr("复制")
                    accessibleName: qsTr("复制连接码")
                    onClicked: root.shares.copy(root.info.code)
                }
            }
        }

        Column {
            width: parent.width
            visible: root.ready
            spacing: Theme.space1
            Label { text: qsTr("PIN（每次连接都要，对方连错 5 次会自动换）") }
            Item {
                width: parent.width
                height: Math.max(pin.implicitHeight, newPin.height)
                Text {
                    id: pin
                    anchors.left: parent.left
                    anchors.verticalCenter: parent.verticalCenter
                    text: root.info.pin || ""
                    color: Theme.text1
                    font.family: Theme.fontMono
                    font.pixelSize: Theme.fontTitle1
                    font.weight: Theme.weightSemibold
                    font.letterSpacing: Theme.space1
                    Accessible.name: qsTr("PIN %1").arg(text)
                }
                OdButton {
                    id: newPin
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    small: true
                    text: qsTr("换一个")
                    accessibleName: qsTr("换一个 PIN")
                    onClicked: root.shares.newDirectPin()
                }
                OdButton {
                    anchors.right: newPin.left
                    anchors.rightMargin: Theme.space2
                    anchors.verticalCenter: parent.verticalCenter
                    small: true
                    text: qsTr("复制")
                    accessibleName: qsTr("复制 PIN")
                    onClicked: root.shares.copy(root.info.pin)
                }
            }
        }

        Text {
            width: parent.width
            visible: (root.info.problem || "") !== ""
            text: root.info.problem || ""
            color: Theme.red
            wrapMode: Text.Wrap
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
        }

        Column {
            width: parent.width
            visible: root.shares && root.shares.directPeople.length > 0
            spacing: Theme.space1
            Label { text: qsTr("经公网直连、总是允许的人（连接不用 PIN、不用你点允许）") }
            Repeater {
                model: root.shares ? root.shares.directPeople : []
                delegate: Item {
                    /// ShareModel.directPeople 的一项
                    required property var modelData
                    width: parent.width
                    height: forget.height
                    Text {
                        anchors.left: parent.left
                        anchors.right: forget.left
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.name
                        elide: Text.ElideRight
                        color: Theme.text1
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontBody
                    }
                    OdButton {
                        id: forget
                        anchors.right: parent.right
                        small: true
                        text: qsTr("取消")
                        accessibleName: qsTr("取消 %1 的总是允许").arg(modelData.name)
                        onClicked: root.shares.setAlwaysAllow(modelData.personId, false)
                    }
                }
            }
        }
    }
}
