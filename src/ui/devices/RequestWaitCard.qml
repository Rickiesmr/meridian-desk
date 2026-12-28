// 连接进度卡（design.md 3b RequestWaitCard；R-006 请求控制）：等对方允许的倒计时和排队位置、正在连接、失败原因。
import QtQuick
import meridiandesk.theme
import "../base"

Rectangle {
    id: root

    /// 连的是哪台电脑
    property string deviceName
    /// 进度：asking 已发请求、waiting 等对方允许、preparing 已放行正在打开画面、
    /// starting 已放行但对方的推流服务还没起来，在等、failed 失败（看 message）、
    /// ended 看过画面后会话结束了（对方断开、被收回，看 message；不是“没能连上”）
    property string outcome
    /// 等对方允许：剩余秒数
    property int secondsLeft: 0
    /// 等对方允许：前面还有几个请求
    property int queuePosition: 0
    /// 失败原因（errors.md 的界面文字）
    property string message
    /// 点了“取消请求”
    signal cancelRequested()
    /// 看完失败原因，点了“好”
    signal dismissRequested()

    implicitHeight: content.implicitHeight + Theme.space4 * 2
    radius: Theme.radiusGroup
    color: Theme.card
    border.width: 1
    border.color: Theme.hairline

    Column {
        id: content
        anchors.left: parent.left
        anchors.right: buttons.left
        anchors.margins: Theme.space4
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.space1

        Text {
            width: parent.width
            wrapMode: Text.Wrap
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontCallout
            font.weight: Theme.weightSemibold
            text: root.outcome === "ended" ? qsTr("和 %1 的连接已结束").arg(root.deviceName)
                : root.outcome === "failed" ? qsTr("没能连上 %1").arg(root.deviceName)
                : root.outcome === "preparing" ? qsTr("正在打开 %1 的画面…").arg(root.deviceName)
                : root.outcome === "starting" ? qsTr("正在等 %1 准备好…").arg(root.deviceName)
                : qsTr("正在连接 %1").arg(root.deviceName)
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            color: root.outcome === "failed" ? Theme.red : Theme.text2
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontFootnote
            text: root.outcome === "failed" || root.outcome === "ended" ? root.message
                : root.outcome === "waiting"
                    ? (root.queuePosition > 0
                        ? qsTr("等待对方允许…还剩 %1 秒，前面还有 %2 个请求").arg(root.secondsLeft).arg(root.queuePosition)
                        : qsTr("等待对方允许…还剩 %1 秒").arg(root.secondsLeft))
                : root.outcome === "preparing" ? qsTr("对方已允许")
                : root.outcome === "starting" ? qsTr("它可能刚开机或刚更新，准备好会自动打开画面") : qsTr("正在发送请求…")
        }
    }

    Row {
        id: buttons
        anchors.right: parent.right
        anchors.rightMargin: Theme.space4
        anchors.verticalCenter: parent.verticalCenter
        spacing: Theme.space2

        OdButton {
            visible: root.outcome === "asking" || root.outcome === "waiting" || root.outcome === "starting"
            text: qsTr("取消请求")
            onClicked: root.cancelRequested()
        }
        OdButton {
            visible: root.outcome === "failed" || root.outcome === "ended"
            text: qsTr("好")
            onClicked: root.dismissRequested()
        }
    }
}
