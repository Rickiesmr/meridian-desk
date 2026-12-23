// 本机设置页（design.md 3b HostSettingsPage；原型「本机设置」.page；R-003 允许被控与权限引导、R-016 防睡眠、
// R-045 远程时暂停隔空投送（只有 Mac 有）、R-010 兜底远程桌面、
// R-007 画质默认值）。侧栏点“本机设置”切过来；内容居中、最宽 680，按节分成圆角卡片，每行左边一个彩色图标块。
// 状态写“可被控 / 缺少权限 / 关着”，缺权限时告诉用户授权后自动生效、不用重启软件。
// 兜底远程桌面打开前先在下面展开确认（要有系统账号密码，R-010 安全基线），点“确认开启”才真的打开。
// iPhone 配对（R-019，K-11）在 host/PairingPinBox。有新版本时顶上多一张 host/UpdateCard，最下面是 host/AboutSection
// （R-014、R-015，K-12，数据在 AboutModel：建好时读一次、之后页面每次显示时重读；侧栏角标也看它有没有新版本）。
import QtQuick
import meridiandesk.theme
import meridiandesk.app
import "../base"
import "../base/icons.js" as Icons
import "../host"
import "../session"

Rectangle {
    id: page

    /// HostModel（Shell 建的，和侧栏本机卡片的开关是同一个）
    property var host
    /// share/InviteWatcher：「远程协助剪贴板识别」开关存在它那里（R-029），交给 AssistSettings
    property var invites
    /// WizardModel（Shell 建的）：「组网账号」一节显示账号、退出登录（R-042）
    property var account
    /// AboutModel：Shell 拿它的 updateVersion 给侧栏“本机设置”算角标（原型 setbadge）
    readonly property alias about: aboutModel

    color: Theme.content
    onVisibleChanged: if (visible) aboutModel.refresh()

    AboutModel {
        id: aboutModel
        Component.onCompleted: refresh()  // 设置页没打开时侧栏角标也要知道有没有新版本
    }

    Text {
        id: title
        text: qsTr("本机设置")
        color: Theme.text1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontTitle1
        font.weight: Theme.weightSemibold
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.leftMargin: Theme.space4 + 2
        anchors.topMargin: Theme.space3 + 2
        Accessible.role: Accessible.Heading
    }

    Flickable {
        anchors.top: title.bottom
        anchors.topMargin: Theme.space2
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        contentHeight: body.implicitHeight + Theme.space8
        boundsBehavior: Flickable.StopAtBounds
        clip: true

        Column {
            id: body
            width: Math.min(Theme.sizeSettings, parent.width - Theme.space6 * 2)
            x: (parent.width - width) / 2
            spacing: Theme.space2

            OdGroupCard {
                visible: aboutModel.updateVersion !== ""
                UpdateCard { width: parent.width; about: aboutModel }
            }

            OdSectionTitle { text: qsTr("被控") }
            OdGroupCard {
                SettingRow {
                    width: parent.width
                    icon: Icons.allow
                    tile: Theme.tileBlue
                    title: qsTr("允许被控")
                    detail: !page.host.allowControl ? qsTr("关着：别人看得到这台电脑，但连不了。")
                          : page.host.hostProblem !== "" ? qsTr("状态：") + page.host.hostProblem
                          : page.host.permissionsOk ? qsTr("状态：可被控。你的其他电脑能直接连；分享来的人第一次连要你点允许。")
                          : qsTr("状态：缺少权限。把下面标“去授权”的都授权后自动变成可被控，不用重启软件。")
                    detailColor: !page.host.allowControl ? Theme.text2 : page.host.hostProblem === "" && page.host.permissionsOk ? Theme.green : Theme.orange
                    checked: page.host.allowControl
                    enabled: page.host.loaded
                    onToggled: (on) => page.host.setAllowControl(on)
                }
                PermissionList {
                    width: parent.width
                    visible: page.host.allowControl
                    items: page.host.permissions
                    onGrantRequested: (name) => page.host.grant(name)
                }
                SettingRow {
                    width: parent.width
                    icon: Icons.moon
                    tile: Theme.tilePurple
                    title: qsTr("防止电脑休眠（强烈推荐开启）")
                    detail: qsTr("电脑一休眠就连不上了。开着「允许被控」时，接着电源的电脑不自动休眠，空闲多久都能连上；笔记本用电池时照常休眠省电，合上盖子后不保证能连。")
                    checked: page.host.noSleepOnPower
                    enabled: page.host.loaded && page.host.allowControl
                    onToggled: (on) => page.host.setNoSleepOnPower(on)
                }
                SettingRow {
                    width: parent.width
                    visible: Qt.platform.os === "osx"
                    icon: Icons.wireless
                    tile: Theme.tileGreen
                    title: qsTr("远程时暂停隔空投送")
                    detail: qsTr("用 Wi-Fi 远程控制或被控时，画面不会因为隔空投送隔一会儿顿一下。这段时间隔空投送、接力和隔空播放用不了，断开后自动恢复。")
                    checked: page.host.pauseAirdrop
                    enabled: page.host.loaded
                    onToggled: (on) => page.host.setPauseAirdrop(on)
                }
            }
            Text {
                width: parent.width
                visible: page.host.loaded && !page.host.allowControl
                leftPadding: Theme.space1
                text: qsTr("「防止电脑休眠」只在允许被控时有用，所以现在不能改。")
                color: Theme.text2
                wrapMode: Text.Wrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
            }

            Item { width: 1; height: Theme.space2 }
            AssistSettings {
                width: parent.width
                invites: page.invites
            }

            Item { width: 1; height: Theme.space2 }
            QualityDefaults { width: parent.width }

            Item { width: 1; height: Theme.space2 }
            OdSectionTitle { text: qsTr("兜底远程桌面") }
            OdGroupCard {
                SettingRow {
                    width: parent.width
                    icon: Icons.fallback
                    tile: Theme.tileGray
                    title: qsTr("允许用兜底远程桌面连这台电脑")
                    detail: !page.host.fallbackSupported ? qsTr("不支持：系统没有远程桌面服务")
                          : qsTr("推流用不了时，你自己的其他电脑还能用系统远程桌面连进来。只放行你自己的电脑，分享来的人连不了。")
                    detailColor: page.host.fallbackSupported ? Theme.text2 : Theme.orange
                    checked: page.host.fallbackDesktop || confirm.visible
                    enabled: page.host.loaded && page.host.fallbackSupported
                    onToggled: (on) => {
                        confirm.visible = on && !page.host.fallbackDesktop
                        if (!on)
                            page.host.setFallbackDesktop(false)
                    }
                }
                OdCallout {
                    id: confirm
                    visible: false
                    tone: Theme.orange
                    title: qsTr("确认开启兜底远程桌面")
                    body: page.host.fallbackConfirmText
                    linkText: qsTr("确认开启")
                    onLinkActivated: {
                        confirm.visible = false
                        page.host.setFallbackDesktop(true)
                    }
                }
            }

            Item { width: 1; height: Theme.space2 }
            OdSectionTitle { text: qsTr("iPhone 配对") }
            OdGroupCard {
                PairingPinBox { host: page.host }
            }

            Item { width: 1; height: Theme.space2 }
            OdSectionTitle { text: qsTr("组网账号") }
            OdGroupCard {
                AccountSection { width: parent.width; account: page.account }
            }

            Item { width: 1; height: Theme.space2 }
            OdSectionTitle { text: qsTr("关于") }
            OdGroupCard {
                AboutSection { about: aboutModel }
            }

            Text {
                width: parent.width
                visible: page.host.error !== ""
                text: page.host.error
                color: Theme.red
                wrapMode: Text.Wrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
            }
        }
    }
}
