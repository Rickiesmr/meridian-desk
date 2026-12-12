// 分享管理页（原型「分享管理」renderShares；design.md 3b SharePage；R-006，K-06；R-029 改版）。侧栏点“分享管理”切过来。
// 用户 2026-12-11：原来的“打开分享页”看不懂，要像 UU 远程。顶上「本设备」卡（名字、地址、允许别人控制、「邀请别人控制」），
// 下面三步说清邀请怎么做（分享仍在 Tailscale 里做：软件不存 API 密钥，D-S2-6，用户选继续用 Tailscale）；
// “已分享给”名单，每人一个“总是允许”开关和“收回分享”；“最近谁连过”连接记录表（只记连上了的，新的在前，最多 50 条）。
// 「本设备」卡下面是「公网直连」卡（R-036：不用 Tailscale，连接码 + PIN）。
// 数据在 ShareModel，页面显示时每 5 秒重读（对方接受、收回都发生在 Tailscale 后台，没有推送）。
import QtQuick
import meridiandesk.theme
import meridiandesk.app
import "../base"
import "../share"

Rectangle {
    id: page

    /// 本机名字（本设备卡上的大字）
    property string selfName
    /// 本机组网地址（本设备卡上的小字）
    property string address
    /// HostModel：本设备卡上的「允许别人控制」开关
    property var host
    /// 点了「邀请别人控制」（Shell 记下时间：之后 30 分钟本机复制到的邀请链接算自己的，R-029）
    signal inviteOpened()

    readonly property var tints: [Theme.tileOrange, Theme.tileBlue, Theme.tileGreen, Theme.tilePurple]

    color: Theme.content

    ShareModel {
        id: shares
        active: page.visible
    }

    Text {
        id: title
        text: qsTr("分享管理")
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

            ThisDeviceCard {
                name: page.selfName
                address: page.address
                host: page.host
                onInviteRequested: {
                    shares.openSharePage()
                    page.inviteOpened()
                }
            }

            DirectCard { shares: shares }

            OdSectionTitle { text: qsTr("怎么邀请别人") }
            InviteSteps {}

            OdSectionTitle { text: qsTr("已分享给") }
            OdGroupCard {
                Repeater {
                    model: shares.shares
                    delegate: ShareRow {
                        /// 名单里第几个（头像颜色按它轮换）
                        required property int index
                        /// ShareModel.shares 的一项
                        required property var modelData
                        name: modelData.name
                        initial: modelData.initial
                        always: modelData.always
                        tint: page.tints[index % page.tints.length]
                        onAlwaysToggled: (on) => shares.setAlwaysAllow(modelData.personId, on)
                        onRevokeRequested: shares.openSharePage()
                    }
                }
                ShareEmpty {
                    visible: shares.loaded && shares.shares.length === 0
                    heading: qsTr("这台电脑还没分享给任何人")
                    detail: qsTr("要别人帮你看电脑时，点上面的「邀请别人控制」，把邀请链接发给对方。")
                }
            }
            Text {
                width: parent.width
                leftPadding: Theme.space1
                text: qsTr("打开“总是允许”的人，以后连接不用你点「允许」，你不在电脑前也能连。收回分享后 10 秒内，对方列表里这台电脑会消失，正在进行的控制会断开，“总是允许”也一并清除。")
                color: Theme.text2
                wrapMode: Text.Wrap
                lineHeight: 1.25
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontCaption
            }
            Text {
                width: parent.width
                visible: shares.error !== ""
                leftPadding: Theme.space1
                text: shares.error
                color: Theme.red
                wrapMode: Text.Wrap
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
            }

            OdSectionTitle { text: qsTr("最近谁连过") }
            OdGroupCard {
                OdTable {
                    visible: shares.history.length > 0
                    headers: [qsTr("时间"), qsTr("谁"), qsTr("从哪台电脑"), qsTr("时长"), qsTr("怎么进来的")]
                    widths: [3, 2, 3, 2.4, 2.4]
                    rows: shares.history.map(h => [h.when, h.who, h.from, h.duration, h.how])
                }
                ShareEmpty {
                    visible: shares.loaded && shares.history.length === 0
                    heading: qsTr("还没有人连过这台电脑")
                    detail: ""
                }
            }
        }
    }
}
