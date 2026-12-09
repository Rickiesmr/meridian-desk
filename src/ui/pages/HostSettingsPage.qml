// 本机设置页（design.md 3b HostSettingsPage；R-003 允许被控与权限引导、R-016 防睡眠、R-010 兜底远程桌面）。从设备页右上角“本机设置”进来。
// 文案照原型「本机设置」：状态写“可被控 / 缺少权限 / 关着”，缺权限时告诉用户授权后自动生效、不用重启软件。
// 兜底远程桌面打开前先在下面展开确认（要有系统账号密码，R-010 安全基线），点“确认开启”才真的打开。
// 画质默认值、iPhone 配对、关于和更新随 K-04、K-11、K-12 加进来。
import QtQuick
import QtQuick.Controls
import onedesk.theme
import onedesk.app
import "../base"
import "../host"
import "../session"

Item {
    id: page

    HostModel {
        id: host
        active: page.StackView.status === StackView.Active
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.card
    }

    OdButton {
        id: back
        text: qsTr("返回设备")
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: Theme.space4
        onClicked: page.StackView.view.pop()
    }

    Text {
        id: title
        text: qsTr("本机设置")
        color: Theme.text1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontTitle1
        font.weight: Theme.weightBold
        anchors.left: parent.left
        anchors.top: back.bottom
        anchors.leftMargin: Theme.space6
        anchors.topMargin: Theme.space4
    }

    Flickable {
        anchors.top: title.bottom
        anchors.topMargin: Theme.space4
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.leftMargin: Theme.space6
        anchors.rightMargin: Theme.space6
        contentHeight: body.implicitHeight + Theme.space6
        clip: true

        Column {
            id: body
            width: parent.width
            spacing: Theme.space3

            Text {
                text: qsTr("被控")
                color: Theme.text2
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
                font.weight: Theme.weightSemibold
            }

            Rectangle {
                width: parent.width
                height: group.implicitHeight + Theme.space4 * 2
                radius: Theme.radiusGroup
                color: Theme.card
                border.width: 1
                border.color: Theme.hairline

                Column {
                    id: group
                    anchors.fill: parent
                    anchors.margins: Theme.space4
                    spacing: Theme.space3

                    SettingRow {
                        width: parent.width
                        title: qsTr("允许被控")
                        detail: !host.allowControl ? qsTr("关着：别人看得到这台电脑，但连不了。")
                              : host.permissionsOk ? qsTr("状态：可被控。你的其他电脑能直接连；分享来的人第一次连要你点允许。")
                              : qsTr("状态：缺少权限。把下面标“去授权”的都授权后自动变成可被控，不用重启软件。")
                        detailColor: !host.allowControl ? Theme.text2 : host.permissionsOk ? Theme.green : Theme.orange
                        checked: host.allowControl
                        enabled: host.loaded
                        onToggled: (on) => host.setAllowControl(on)
                    }

                    PermissionList {
                        width: parent.width
                        visible: host.allowControl
                        items: host.permissions
                        onGrantRequested: (name) => host.grant(name)
                    }

                    SettingRow {
                        width: parent.width
                        title: qsTr("接着电源时不睡眠")
                        detail: qsTr("开着「允许被控」时，接着电源的电脑不自动睡眠，空闲多久都能连上。笔记本合上盖子后不保证能连。")
                        checked: host.noSleepOnPower
                        enabled: host.loaded && host.allowControl
                        onToggled: (on) => host.setNoSleepOnPower(on)
                    }
                }
            }

            Text {
                width: parent.width
                visible: host.loaded && !host.allowControl
                text: qsTr("「接着电源时不睡眠」只在允许被控时有用，所以现在不能改。")
                color: Theme.text3
                wrapMode: Text.Wrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontFootnote
            }

            QualityDefaults {
                width: parent.width
            }

            Rectangle {
                width: parent.width
                height: fallbackGroup.implicitHeight + Theme.space4 * 2
                radius: Theme.radiusGroup
                color: Theme.card
                border.width: 1
                border.color: Theme.hairline

                Column {
                    id: fallbackGroup
                    anchors.fill: parent
                    anchors.margins: Theme.space4
                    spacing: Theme.space3

                    SettingRow {
                        width: parent.width
                        title: qsTr("兜底远程桌面")
                        detail: !host.fallbackSupported ? qsTr("不支持：系统没有远程桌面服务")
                              : qsTr("推流用不了时，你自己的其他电脑还能用系统远程桌面连进来。只放行你自己的电脑，分享来的人连不了。")
                        detailColor: host.fallbackSupported ? Theme.text2 : Theme.orange
                        checked: host.fallbackDesktop || confirm.visible
                        enabled: host.loaded && host.fallbackSupported
                        onToggled: (on) => {
                            confirm.visible = on && !host.fallbackDesktop
                            if (!on)
                                host.setFallbackDesktop(false)
                        }
                    }

                    OdCallout {
                        id: confirm
                        visible: false
                        tone: Theme.orange
                        title: qsTr("确认开启兜底远程桌面")
                        body: host.fallbackConfirmText
                        linkText: qsTr("确认开启")
                        onLinkActivated: {
                            confirm.visible = false
                            host.setFallbackDesktop(true)
                        }
                    }
                }
            }

            Text {
                width: parent.width
                visible: host.error !== ""
                text: host.error
                color: Theme.red
                wrapMode: Text.Wrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
            }
        }
    }
}
