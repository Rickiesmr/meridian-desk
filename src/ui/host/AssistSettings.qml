// 本机设置里的「远程协助」一节（R-029、R-031）：两个开关都存在 onedesk.ini，主界面和后台模式共用一份。
//   - 远程协助剪贴板识别（R-029）：开关在 share/InviteWatcher 里（它在主界面里一直跑着），这里只是显示和改它；
//   - 被控时拖拽文件显示发送浮窗（R-031，默认开）：后台模式的发送浮窗每次会话开始时读 host/dropSendPad。
import QtQuick
import QtCore
import onedesk.theme
import "../base"
import "../base/icons.js" as Icons

Column {
    id: root

    /// share/InviteWatcher：剪贴板识别的开关
    property var invites

    spacing: Theme.space2

    Settings {
        id: prefs
        category: "host"
        /// 被控时显示发送浮窗（R-031）
        property bool dropSendPad: true
    }

    OdSectionTitle { text: qsTr("远程协助") }
    OdGroupCard {
        width: parent.width
        SettingRow {
            width: parent.width
            icon: Icons.link
            tile: Theme.tileBlue
            title: qsTr("远程协助剪贴板识别")
            detail: qsTr("开启后，复制了别人发来的邀请链接，Meridian Desk 会提示一键接受，接受后就能控制对方分享的电脑。")
            checked: root.invites ? root.invites.enabledPref : false
            enabled: !!root.invites
            onToggled: (on) => root.invites.enabledPref = on
        }
        SettingRow {
            width: parent.width
            icon: Icons.download
            tile: Theme.tileGreen
            title: qsTr("被控时拖拽文件显示发送浮窗")
            detail: qsTr("开启后，被控时屏幕右侧出现发送浮窗，把文件拖进去就发给正在控制这台电脑的人，存进对方的「下载」。")
            checked: prefs.dropSendPad
            onToggled: (on) => prefs.dropSendPad = on
        }
    }
}
