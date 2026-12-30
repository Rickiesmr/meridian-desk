// 设备页列表顶上的“本机服务断开了”（R-004）：自己占一块把列表往下推。原来居中压在列表上，和设备行叠在一起看不清
// （2026-12-14 体验审查，bugfix.md 2026-12-30）。这时各台的状态由 DevicesModel 换成“状态未知”。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// 点了「重试」
    signal retryRequested()
    /// 点了「打开日志目录」
    signal logsRequested()

    spacing: Theme.space2

    OdCallout {
        tone: Theme.orange
        title: qsTr("这台电脑的 Meridian Desk 服务断开了")
        body: qsTr("正在自动重连，别的电脑不用操作。一直连不上时重启这台电脑，或者看看日志。")
    }
    Row {
        spacing: Theme.space2
        OdButton { small: true; text: qsTr("重试"); onClicked: root.retryRequested() }
        OdButton { small: true; text: qsTr("打开日志目录"); onClicked: root.logsRequested() }
    }
}
