// 设置页里“标题 + 说明 + 开关”的一行（design.md 3b HostSettingsPage）。从 HostSettingsPage 拆出来：页面加了兜底远程桌面后超过 200 行。
import QtQuick
import onedesk.theme
import "../base"

Item {
    id: settingRow
    /// 这一项的名字
    property string title
    /// 下面的说明
    property string detail
    /// 说明的颜色（状态用绿 / 橙）
    property color detailColor: Theme.text2
    /// 开关是否打开
    property bool checked
    /// 用户拨了开关
    signal toggled(bool on)

    implicitHeight: Math.max(texts.implicitHeight, sw.implicitHeight)

    Column {
        id: texts
        anchors.left: parent.left
        anchors.right: sw.left
        anchors.rightMargin: Theme.space4
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.space1 / 2
        Text {
            text: settingRow.title
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: Theme.weightMedium
        }
        Text {
            width: parent.width
            text: settingRow.detail
            color: settingRow.detailColor
            wrapMode: Text.Wrap
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
        }
    }

    OdSwitch {
        id: sw
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        checked: settingRow.checked
        enabled: settingRow.enabled
        accessibleName: settingRow.title
        onToggled: (on) => settingRow.toggled(on)
    }
}
