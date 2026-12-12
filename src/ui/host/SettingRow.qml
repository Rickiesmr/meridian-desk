// 设置页里的一行（原型 .li）：左边 28 像素的彩色图标块，中间标题 + 说明，右边开关（design.md 3b HostSettingsPage）。
// 从 HostSettingsPage 拆出来：页面加了兜底远程桌面后超过 200 行。
import QtQuick
import meridiandesk.theme
import "../base"

Item {
    id: settingRow
    /// 这一项的名字
    property string title
    /// 下面的说明
    property string detail
    /// 说明的颜色（状态用绿 / 橙）
    property color detailColor: Theme.text2
    /// 图标路径（base/icons.js）和图标块颜色（Theme.tileBlue 等）；没给图标时不画图标块
    property string icon
    /// 图标底块颜色（原型 .ic 的蓝、绿、橙、紫、灰）
    property color tile: Theme.tileBlue
    /// 开关是否打开
    property bool checked
    /// 用户拨了开关
    signal toggled(bool on)

    implicitHeight: Math.max(texts.implicitHeight, sw.implicitHeight, Theme.sizeTileIcon) + Theme.space3 + Theme.space2

    Rectangle {
        id: tileBox
        visible: settingRow.icon !== ""
        width: visible ? Theme.sizeTileIcon : 0
        height: Theme.sizeTileIcon
        radius: Theme.radiusControl - 1
        color: settingRow.tile
        anchors.left: parent.left
        anchors.verticalCenter: parent.verticalCenter
        OdIcon {
            anchors.centerIn: parent
            width: Theme.sizeNavIcon
            height: width
            strokeWidth: 1.5
            color: Theme.textOnAccent
            path: settingRow.icon
        }
    }

    Column {
        id: texts
        anchors.left: tileBox.right
        anchors.leftMargin: tileBox.visible ? Theme.space3 : 0
        anchors.right: sw.left
        anchors.rightMargin: Theme.space4
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.space1 / 2
        Text {
            text: settingRow.title
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
        }
        Text {
            width: parent.width
            visible: settingRow.detail !== ""
            text: settingRow.detail
            color: settingRow.detailColor
            wrapMode: Text.Wrap
            lineHeight: 1.25
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCaption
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
