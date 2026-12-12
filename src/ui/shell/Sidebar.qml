// 主窗口侧栏（原型 .side）：品牌（图标底下一圈蓝色柔光 + “远程控制”小字）、导航（设备 / 分享管理 / 本机设置）、底部本机卡片。
// 收起（窗口窄于 Theme.breakMedium，或点了最底下的 SidebarToggle）时只剩图标。分享管理是 K-06 加的（R-006），顺序同原型。
// 用户 2026-12-11 要“有层次感、有动态效果”：选中项是浮起的白卡（阴影 + 左侧蓝色指示条），换页时弹性滑过去、指示条先缩后伸；
// 各项是彩色图标块，悬停放大、按下回弹，打开窗口时依次滑入一次（NavItem）。
import QtQuick
import QtQuick.Effects
import meridiandesk.theme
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
    /// 窗口够宽、侧栏张得开时才显示底部的收起 / 张开按钮
    property bool canToggle: true
    /// 点了底部的收起 / 张开按钮
    signal toggleRequested()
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

        Item {
            id: brandIcon
            width: Theme.sizeIconBox - Theme.space1
            height: width
            Image {  // 底下一圈蓝色柔光阴影，像放在桌上的 App 图标
                anchors.fill: parent
                source: "qrc:/meridiandesk/meridian.svg"
                sourceSize.width: width
                sourceSize.height: height
                layer.enabled: true
                layer.effect: MultiEffect {
                    shadowEnabled: true
                    shadowColor: Theme.glow
                    shadowVerticalOffset: Theme.space1
                    shadowBlur: 0.8
                    blurMax: Theme.space4
                }
            }
        }
        Column {
            visible: !root.compact
            anchors.verticalCenter: parent.verticalCenter
            Text {
                text: "Meridian Desk"
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
                font.weight: Theme.weightSemibold
            }
            Text {
                text: qsTr("远程控制")
                color: Theme.text3
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
            }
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

        // 选中项的浮起卡片：在几项之间弹性滑过去（design-system motion.select 的同一条 spring），左侧指示条先缩后伸
        Rectangle {
            id: selected
            readonly property Item at: root.current === "settings" ? settingsItem : root.current === "shares" ? sharesItem : devicesItem
            width: parent.width
            y: at.y
            height: at.height
            radius: Theme.radiusButton
            color: Theme.card
            border.width: 1
            border.color: Theme.hairline
            layer.enabled: true
            layer.effect: MultiEffect {
                shadowEnabled: true
                shadowColor: Theme.artShadow
                shadowOpacity: 0.35
                shadowVerticalOffset: Theme.space1 / 2
                shadowBlur: 0.5
                blurMax: Theme.space3
            }
            onAtChanged: if (!reducedMotion) pulse.restart()
            Behavior on y {
                NumberAnimation { duration: reducedMotion ? 0 : Theme.durationSelect; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
            }
            Rectangle {
                id: indicator
                visible: !root.compact
                x: Theme.space1 / 2
                anchors.verticalCenter: parent.verticalCenter
                width: Theme.space1 - 1
                height: Theme.space4
                radius: width / 2
                color: Theme.accent
            }
            SequentialAnimation {
                id: pulse
                NumberAnimation { target: indicator; property: "height"; to: Theme.space1; duration: Theme.durationSelect / 3 }
                NumberAnimation { target: indicator; property: "height"; to: Theme.space4; duration: Theme.durationSelect; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
            }
        }

        Column {
            id: items
            width: parent.width
            spacing: Theme.space1 / 2
            NavItem {
                id: devicesItem
                width: parent.width
                tile: Theme.tileBlue
                text: qsTr("设备")
                icon: Icons.navDevices
                compact: root.compact
                current: root.current === "devices"
                onClicked: root.navigated("devices")
            }
            NavItem {
                id: sharesItem
                width: parent.width
                tile: Theme.tileGreen
                text: qsTr("分享管理")
                icon: Icons.navShares
                compact: root.compact
                current: root.current === "shares"
                onClicked: root.navigated("shares")
            }
            NavItem {
                id: settingsItem
                width: parent.width
                tile: Theme.tileGray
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
        anchors.bottom: toggle.visible ? toggle.top : parent.bottom
        anchors.margins: Theme.space3
        name: root.selfName
        address: root.address
        host: root.host
        onSettingsRequested: root.navigated("settings")
    }

    SidebarToggle {  // 最底下：张开时靠左和本机卡片对齐，收起时居中
        id: toggle
        visible: root.canToggle
        x: root.compact ? (root.width - width) / 2 : Theme.space3 + Theme.space1
        anchors.bottom: parent.bottom
        anchors.bottomMargin: Theme.space3
        collapsed: root.compact
        onToggled: root.toggleRequested()
    }
}
