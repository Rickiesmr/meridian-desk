// 主窗口侧栏（原型 .side）：“Meridian Desk”小标题、导航（设备 / 分享管理 / 本机设置，选中项底下有滑块跟着动）、底部本机卡片。
// 收起（窗口窄于 Theme.breakMedium）时只剩导航图标。分享管理是 K-06 加的（R-006），顺序同原型。
import QtQuick
import onedesk.theme
import "../base/icons.js" as Icons

Rectangle {
    id: root

    /// 当前页：devices / shares / settings
    property string current: "devices"
    /// 窗口窄于 980 时收成 64 宽，只显示图标
    property bool compact: false
    /// 本机名字、组网地址（本机卡片）
    property string selfName
    /// 本机组网地址
    property string address
    /// HostModel：允许被控开关和权限状态
    property var host
    /// 有新版本（AboutModel.updateVersion 不为空）：“本机设置”角标多算 1（原型 setbadge）
    property bool updateAvailable: false
    /// 点了导航项或本机卡片里的“去本机设置授权”
    signal navigated(string view)

    color: Theme.sidebar

    Rectangle {  // 右边的分隔线
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        width: 1
        color: Theme.hairline
    }

    Row {
        id: heading
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.leftMargin: root.compact ? (root.width - brandIcon.width) / 2 : Theme.space4
        anchors.topMargin: Theme.space5
        spacing: Theme.space2
        Accessible.role: Accessible.Heading
        Accessible.name: "Meridian Desk"

        Image {
            id: brandIcon
            source: "qrc:/onedesk/meridian.svg"
            width: Theme.sizeIconGlyph
            height: width
            sourceSize.width: width
            sourceSize.height: height
        }
        Text {
            visible: !root.compact
            anchors.verticalCenter: parent.verticalCenter
            text: "Meridian Desk"
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: Theme.weightSemibold
        }
    }

    Item {
        id: nav
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: heading.bottom
        anchors.margins: Theme.space3
        anchors.topMargin: Theme.space4
        height: items.height

        // 选中项的底：在两项之间滑过去（design-system motion.select 的同一条 spring）
        Rectangle {
            readonly property Item at: root.current === "settings" ? settingsItem : root.current === "shares" ? sharesItem : devicesItem
            width: parent.width
            y: at.y
            height: at.height
            radius: Theme.radiusButton
            color: Theme.sidebarSelection
            Behavior on y {
                NumberAnimation { duration: reducedMotion ? 0 : Theme.durationSelect; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
            }
        }

        Column {
            id: items
            width: parent.width
            spacing: Theme.space1 / 2
            NavItem {
                id: devicesItem
                width: parent.width
                text: qsTr("设备")
                icon: Icons.navDevices
                compact: root.compact
                current: root.current === "devices"
                onClicked: root.navigated("devices")
            }
            NavItem {
                id: sharesItem
                width: parent.width
                text: qsTr("分享管理")
                icon: Icons.navShares
                compact: root.compact
                current: root.current === "shares"
                onClicked: root.navigated("shares")
            }
            NavItem {
                id: settingsItem
                width: parent.width
                text: qsTr("本机设置")
                icon: Icons.navSettings
                badge: (root.host && root.host.loaded && root.host.allowControl
                        ? root.host.permissions.filter(p => !p.granted).length : 0) + (root.updateAvailable ? 1 : 0)
                compact: root.compact
                current: root.current === "settings"
                onClicked: root.navigated("settings")
            }
        }
    }

    MeCard {
        visible: !root.compact
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: Theme.space3
        name: root.selfName
        address: root.address
        host: root.host
        onSettingsRequested: root.navigated("settings")
    }
}
