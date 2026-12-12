// 分享管理页的“怎么邀请别人”三步（R-029）：分享仍在 Tailscale 里做（用户 2026-12-11 选继续用 Tailscale、不存 API 密钥，
// 软件生成不了邀请链接），所以把那一下浏览器操作写成三步，一行排开，编号就是先后顺序。
import QtQuick
import meridiandesk.theme

Row {
    id: root

    readonly property var steps: [
        { title: qsTr("点「邀请别人控制」"), detail: qsTr("浏览器会打开 Tailscale 里这台电脑的页面") },
        { title: qsTr("点「Share」，复制链接"), detail: qsTr("在打开的页面里点 Share，生成并复制邀请链接") },
        { title: qsTr("发给对方"), detail: qsTr("对方复制链接后打开 Meridian Desk，会提示一键接受，然后就能请求控制这台电脑") }
    ]

    width: parent ? parent.width : 0
    spacing: Theme.space2

    Repeater {
        model: root.steps
        Rectangle {
            /// 第几步（从 0 起）
            required property int index
            /// 这一步的 { title, detail }
            required property var modelData
            width: (root.width - root.spacing * (root.steps.length - 1)) / root.steps.length
            implicitHeight: col.implicitHeight + Theme.space3 * 2
            height: root.tallest
            radius: Theme.radiusGroup
            color: Theme.card
            border.width: 1
            border.color: Theme.hairline
            Accessible.role: Accessible.StaticText
            Accessible.name: qsTr("第 %1 步：%2。%3").arg(index + 1).arg(modelData.title).arg(modelData.detail)

            Column {
                id: col
                x: Theme.space3
                y: Theme.space3
                width: parent.width - Theme.space3 * 2
                spacing: Theme.space2
                Rectangle {
                    width: Theme.space5
                    height: width
                    radius: width / 2
                    color: Theme.accent
                    Text {
                        anchors.centerIn: parent
                        text: index + 1
                        color: Theme.textOnAccent
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontFootnote
                        font.weight: Theme.weightSemibold
                    }
                }
                Text {
                    width: parent.width
                    text: modelData.title
                    color: Theme.text1
                    wrapMode: Text.Wrap
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                    font.weight: Theme.weightSemibold
                }
                Text {
                    width: parent.width
                    text: modelData.detail
                    color: Theme.text2
                    wrapMode: Text.Wrap
                    lineHeight: 1.25
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontFootnote
                }
            }
        }
    }

    /// 三张卡里最高那张的高度，三张一样高（窗口变宽变窄、文字换行变了都跟着重算）
    readonly property real tallest: {
        let h = 0
        for (let i = 0; i < children.length; i++)
            h = Math.max(h, children[i].implicitHeight || 0)
        return h
    }
}
