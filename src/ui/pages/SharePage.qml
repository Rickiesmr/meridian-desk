// 分享管理页（原型「分享管理」renderShares；design.md 3b SharePage；R-006，K-06）。侧栏点“分享管理”切过来。
// 三节：顶上“分享这台电脑”（在浏览器打开 Tailscale 后台本机的分享页，分享和收回都在那里做，软件不存 API 密钥，D-S2-6）；
// “已分享给”名单，每人一个“总是允许”开关和“收回分享”；“最近谁连过”连接记录表（只记连上了的，新的在前，最多 50 条）。
// 数据在 ShareModel，页面显示时每 5 秒重读（对方接受、收回都发生在 Tailscale 后台，没有推送）。
import QtQuick
import onedesk.theme
import onedesk.app
import "../base"
import "../base/icons.js" as Icons
import "../share"

Rectangle {
    id: page

    /// 本机名字（导语里写“把这台电脑（名字）分享给……”）
    property string selfName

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

            Text {
                width: parent.width
                leftPadding: Theme.space1
                text: qsTr("把这台电脑（%1）分享给家人朋友，对方就能请求控制它。每次第一次连接，都要有人在这台电脑前点「允许」。").arg(page.selfName)
                color: Theme.text2
                wrapMode: Text.Wrap
                lineHeight: 1.3
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
            }

            OdGroupCard {
                Item {
                    width: parent.width
                    height: Math.max(shareText.implicitHeight, Theme.sizeTileIcon) + Theme.space3 + Theme.space2
                    Rectangle {
                        id: tile
                        width: Theme.sizeTileIcon
                        height: width
                        radius: Theme.radiusControl - 1
                        color: Theme.tileBlue
                        anchors.verticalCenter: parent.verticalCenter
                        OdIcon {
                            anchors.centerIn: parent
                            width: Theme.sizeNavIcon
                            height: width
                            strokeWidth: 1.6
                            color: Theme.textOnAccent
                            path: Icons.link
                        }
                    }
                    Column {
                        id: shareText
                        anchors.left: tile.right
                        anchors.leftMargin: Theme.space3
                        anchors.right: openBtn.left
                        anchors.rightMargin: Theme.space3
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: Theme.space1 / 2
                        Text {
                            text: qsTr("分享这台电脑")
                            color: Theme.text1
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontBody
                        }
                        Text {
                            width: parent.width
                            text: qsTr("会在浏览器里打开 Tailscale 后台这台电脑的分享页：复制邀请链接发给对方，对方接受后就能在自己的Meridian Desk里看到它。Meridian Desk不保存你的 Tailscale 密钥。")
                            color: Theme.text2
                            wrapMode: Text.Wrap
                            lineHeight: 1.25
                            font.family: Theme.fontFamily
                            font.pixelSize: Theme.fontCaption
                        }
                    }
                    OdButton {
                        id: openBtn
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        small: true
                        kind: "primary"
                        text: qsTr("打开分享页")
                        onClicked: shares.openSharePage()
                    }
                }
            }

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
                    detail: qsTr("要别人帮你看电脑时，点上面的「打开分享页」，把邀请链接发给对方。")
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
