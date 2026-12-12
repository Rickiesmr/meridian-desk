// 允许弹窗（原型 .ask；design.md 3b AllowPrompt；R-006 第 2 条、术语表「允许弹窗」）：分享来的人请求控制这台电脑时，
// 屏幕顶部居中弹出，写清谁（显示名 + 登录名：显示名谁都能改、登录名冒充不了）、用哪台电脑，“允许 / 拒绝”，
// 可勾“总是允许此人”。60 秒没人点由组网服务自动拒绝，这里只按它给的剩余秒数往下数给人看；队列里还有别人时在底下写出来。
// 独立的顶层窗口，同 NoticeStack：无边框、总在最前、不进任务栏。要接焦点（键盘能点允许 / 拒绝），所以不设 WindowDoesNotAcceptFocus。
import QtQuick
import QtQuick.Window
import meridiandesk.theme
import "../base"

Window {
    id: prompt

    /// 后台模式视图模型（AgentModel）：队首请求和回答
    property var agent

    /// 内部用：倒计时还剩几秒（每次队列变了从 agent.askSeconds 重新数）
    property int left: 0

    transientParent: null
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：程序不在前台时也显示（工具窗口默认会藏起来，后台模式从不在前台）
    color: "transparent"
    visible: agent.askVisible
    width: Theme.sizeAsk
    height: card.implicitHeight
    x: Screen.virtualX + (Screen.width - width) / 2
    y: Screen.virtualY + Theme.space8
    onClosing: close => close.accepted = false  // 只能点允许或拒绝

    Connections {
        target: prompt.agent
        function onAskChanged() {
            prompt.left = prompt.agent.askSeconds
            always.checked = false  // 换了一个人，勾选不带过去
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: prompt.visible && prompt.left > 0
        onTriggered: prompt.left -= 1
    }

    Rectangle {
        id: card
        anchors.fill: parent
        implicitHeight: body.implicitHeight + Theme.space4 + Theme.space3
        radius: Theme.radiusNotice
        color: Theme.hud
        border.width: 1
        border.color: Theme.hairline
        Accessible.role: Accessible.AlertMessage
        Accessible.name: title.text + "。" + detail.text

        Column {
            id: body
            x: Theme.space4
            y: Theme.space4
            width: parent.width - x * 2
            spacing: Theme.space3

            Row {
                width: parent.width
                spacing: Theme.space3
                Rectangle {
                    id: avatar
                    width: Theme.sizeAvatar
                    height: width
                    radius: width / 2
                    color: Theme.tileOrange
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        anchors.centerIn: parent
                        text: prompt.agent.askWho.slice(0, 1).toUpperCase()
                        color: Theme.textOnAccent
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontFootnote
                        font.weight: Theme.weightSemibold
                    }
                }
                Column {
                    width: parent.width - avatar.width - parent.spacing
                    spacing: Theme.space1 / 2
                    Text {
                        id: title
                        width: parent.width
                        text: qsTr("%1 想控制这台电脑").arg(prompt.agent.askWho)
                        color: Theme.text1
                        elide: Text.ElideRight
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontCallout
                        font.weight: Theme.weightSemibold
                        Accessible.role: Accessible.Heading
                    }
                    Text {
                        id: detail
                        width: parent.width
                        // 公网直连（R-036）的名字是对方自己填的，没经 Tailscale 核实：提醒确认是自己给过连接码和 PIN 的人
                        text: prompt.agent.askDirect
                              ? qsTr("“%1”是对方自己填的名字，%2，用「%3」。确认是你给过连接码和 PIN 的人再允许。允许后对方能看到屏幕、用键盘鼠标，你随时能断开。")
                                .arg(prompt.agent.askWho).arg(prompt.agent.askLogin).arg(prompt.agent.askFrom)
                              : qsTr("%1（%2）用「%3」，通过你的分享发来请求。允许后对方能看到屏幕、用键盘鼠标，你随时能断开。")
                                .arg(prompt.agent.askWho).arg(prompt.agent.askLogin).arg(prompt.agent.askFrom)
                        color: Theme.text2
                        wrapMode: Text.Wrap
                        lineHeight: 1.25
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontCaption
                    }
                }
            }

            OdCheckbox {
                id: always
                text: qsTr("总是允许此人（以后不再问，你不在也能连）")
            }

            Row {
                width: parent.width
                spacing: Theme.space2
                OdButton {
                    width: (parent.width - parent.spacing) / 2
                    text: qsTr("拒绝")
                    onClicked: prompt.agent.answer(false, false)
                }
                OdButton {
                    width: (parent.width - parent.spacing) / 2
                    kind: "primary"
                    text: qsTr("允许")
                    onClicked: prompt.agent.answer(true, always.checked)
                }
            }

            Rectangle {  // 剩余时间条（原型 .waitbar）
                width: parent.width
                height: Theme.sizeWaitbar
                radius: height / 2
                color: Theme.field
                clip: true
                Rectangle {
                    width: parent.width * Math.max(0, prompt.left) / 60
                    height: parent.height
                    radius: parent.radius
                    color: Theme.accent
                    Behavior on width { NumberAnimation { duration: Theme.durationSlow } }
                }
            }

            Item {
                width: parent.width
                height: countdown.implicitHeight
                Text {
                    id: countdown
                    text: qsTr("%1 秒内没人点会自动拒绝").arg(Math.max(0, prompt.left))
                    color: Theme.text2
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontCaption
                }
                Text {
                    anchors.right: parent.right
                    visible: prompt.agent.queued > 0
                    width: Math.min(implicitWidth, parent.width - countdown.implicitWidth - Theme.space3)
                    elide: Text.ElideRight
                    text: qsTr("还有 %1 个请求在排队：%2").arg(prompt.agent.queued).arg(prompt.agent.nextWho)
                    color: Theme.text2
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontCaption
                }
            }
        }
    }
}
