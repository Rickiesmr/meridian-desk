// 侧栏底部的本机卡片（原型 .me）：本机名字，“本机 100.x，可被控”，「允许被控」开关；开着但缺系统权限时一行橙字
// 带到本机设置去授权（R-003）。开关和本机设置页是同一个设置（HostModel → 组网服务）。
import QtQuick
import meridiandesk.theme
import "../base"

Rectangle {
    id: root

    /// 本机名
    property string name
    /// 本机组网地址（100.x）
    property string address
    /// HostModel
    property var host
    /// 点了“去本机设置授权”
    signal settingsRequested()

    readonly property bool loaded: host && host.loaded
    readonly property string hostState: !loaded ? "" : !host.allowControl ? qsTr("未开放控制")
                                  : host.hostProblem !== "" ? qsTr("推流异常")
                                  : host.permissionsOk ? qsTr("可被控") : qsTr("缺少权限")

    implicitHeight: body.implicitHeight + Theme.space3 * 2
    radius: Theme.radiusGroup
    color: Theme.card
    border.width: 1
    border.color: Theme.hairline

    Column {
        id: body
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: Theme.space3
        spacing: Theme.space1 / 2

        Text {
            width: parent.width
            text: root.name || qsTr("本机")
            color: Theme.text1
            elide: Text.ElideRight
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: Theme.weightSemibold
        }
        Text {
            width: parent.width
            text: [root.address ? qsTr("本机 %1").arg(root.address) : qsTr("本机"), root.hostState].filter(s => s).join(qsTr("，"))
            color: Theme.text2
            elide: Text.ElideRight
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
        }
        Item {
            width: parent.width
            height: Theme.space2
        }
        Item {
            width: parent.width
            height: toggle.height
            Text {
                text: qsTr("允许被控")
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                anchors.verticalCenter: parent.verticalCenter
            }
            OdSwitch {
                id: toggle
                anchors.right: parent.right
                checked: root.loaded && root.host.allowControl
                enabled: root.loaded
                accessibleName: qsTr("允许被控")
                onToggled: on => root.host.setAllowControl(on)
            }
        }
        Text {
            width: parent.width
            visible: root.loaded && root.host.allowControl && !root.host.permissionsOk
            topPadding: Theme.space2
            text: qsTr("还缺系统权限，<a href=\"settings\">去本机设置授权</a>")
            textFormat: Text.StyledText
            linkColor: Theme.accent
            color: Theme.orange
            wrapMode: Text.Wrap
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
            onLinkActivated: root.settingsRequested()
        }
    }
}
