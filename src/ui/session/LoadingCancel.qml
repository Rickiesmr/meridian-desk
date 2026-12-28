// 等画面那一页底下的“取消连接”（用户 2026-12-29：“遇到卡机就一直在正在连接中”）。点了以后要等手头那一步停下来，
// 通常不到一秒，这时写“正在取消…”，不能再点。Esc 也行。
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// 已经点过了
    property bool leaving
    /// 点了“取消连接”，只发一次
    signal cancelRequested()

    function leave() {
        if (leaving) return
        leaving = true
        cancelRequested()
    }

    spacing: Theme.space3

    Shortcut { sequence: "Esc"; onActivated: root.leave() }
    OdButton {
        anchors.horizontalCenter: parent.horizontalCenter
        kind: "hud"
        text: root.leaving ? qsTr("正在取消…") : qsTr("取消连接")
        enabled: !root.leaving
        onClicked: root.leave()
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        text: qsTr("连上后按 Ctrl+Alt+Shift+Q 可以随时断开")
        color: Theme.streamText
        opacity: 0.45
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
    }
}
