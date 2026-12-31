// 断网重连的遮罩（R-018，K-09；样子照原型 prototype/index.html 的 netDrop：.over 深色遮罩 + .bigspin）。
// 正在重连时盖住整个主窗口：转圈、“正在重连”、已等几秒、“不等了，断开”。moonlight 的串流窗口断流后已经关了，
// 重开流时它的“正在连接”页面推在页面栈里，这层在弹出层上，盖住它，免得每次重试都闪一下。
// 重连没成、会话结束时换成“会话已断开”和原因，点“回到设备列表”收起。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import "../base"

Popup {
    id: root

    /// 正在重连
    property bool reconnecting
    /// 已经等了几秒
    property int secondsDown
    /// 会话在重连中结束了：显示“会话已断开”
    property bool ended
    /// 连的是哪台电脑
    property string deviceName
    /// 结束的原因（errors.md 的界面文字）
    property string reason
    /// 顶上留多高给标签条（specs/006 R-607：重连时也能换到别的电脑）
    property int headroom: 0
    /// 还有别的标签：看完原因不是回设备列表
    property bool others: false
    /// 点了“不等了，断开”
    signal giveUpRequested()
    /// 看完“会话已断开”，点了“回到设备列表”
    signal dismissRequested()

    parent: Overlay.overlay
    y: headroom
    width: parent ? parent.width : 0
    height: parent ? parent.height - headroom : 0
    visible: reconnecting || ended
    modal: false  // 自己铺满了，挡得住下面；开着的话标签条也点不了
    dim: false
    closePolicy: Popup.NoAutoClose
    padding: 0

    background: Rectangle {
        color: Theme.streamScrim
    }

    enter: Transition {
        NumberAnimation { property: "opacity"; from: 0; to: 1; duration: Theme.durationFast }
    }

    contentItem: Item {
        Accessible.role: Accessible.Dialog
        Accessible.name: title.text

        Column {
            anchors.centerIn: parent
            width: Theme.sizeReconnectBox
            spacing: Theme.space3

            Canvas {
                id: spinner
                visible: root.reconnecting
                anchors.horizontalCenter: parent.horizontalCenter
                width: Theme.sizeSpinner
                height: Theme.sizeSpinner
                onPaint: {
                    const c = getContext("2d"), r = (width - Theme.sizeSpinnerStroke) / 2
                    c.reset()
                    c.lineWidth = Theme.sizeSpinnerStroke
                    c.strokeStyle = Theme.streamSpinTrack
                    c.beginPath(); c.arc(width / 2, height / 2, r, 0, 2 * Math.PI); c.stroke()
                    c.strokeStyle = Theme.streamText
                    c.beginPath(); c.arc(width / 2, height / 2, r, -Math.PI / 2, 0); c.stroke()
                }
                RotationAnimator on rotation {
                    running: spinner.visible && root.visible
                    from: 0
                    to: 360
                    duration: Theme.durationSpin
                    loops: Animation.Infinite
                }
            }

            Text {
                id: title
                anchors.horizontalCenter: parent.horizontalCenter
                text: root.reconnecting ? qsTr("正在重连") : qsTr("会话已断开")
                color: Theme.streamText
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontTitle2
                font.weight: Theme.weightSemibold
            }

            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: root.reconnecting
                      ? qsTr("网络断了，Meridian Desk在自动重连，不用做什么。已等 %1 秒；超过 60 秒还连不上会断开并说明原因。")
                        .arg(root.secondsDown)
                      : qsTr("和「%1」的连接断了：%2。等网络恢复、那台电脑重新上线后再连。").arg(root.deviceName).arg(root.reason)
                color: Theme.streamText
                opacity: 0.8
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontBody
            }

            OdButton {
                anchors.horizontalCenter: parent.horizontalCenter
                kind: root.reconnecting ? "hud" : "primary"
                text: root.reconnecting ? qsTr("不等了，断开") : root.others ? qsTr("关闭标签") : qsTr("回到设备列表")
                onClicked: root.reconnecting ? root.giveUpRequested() : root.dismissRequested()
            }
        }
    }
}
