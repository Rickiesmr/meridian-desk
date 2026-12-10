// 主窗口的首页（原型 .window 的两栏：侧栏 220 + 内容；窗口窄于 Theme.breakMedium 时侧栏只剩图标 64）：
// 侧栏切“设备 / 分享管理 / 本机设置”（分享管理 K-06），右边显示选中的那一页。
// 还没登录组网时自动推出首次向导（R-002），盖住整个窗口；串流层（SessionLayer）放在这里，切页时不丢。
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import onedesk.theme
import onedesk.app
import "shell"
import "pages"
import "session"

Item {
    id: shell

    /// 当前页：devices / shares / settings。后台模式通知上点“去更新”拉起的主窗口一开始就是 settings（onedeskui.cpp startView）
    property string view: startView === "settings" ? "settings" : "devices"
    /// 根页面栈（MainWindow 的 stackView）：向导、串流页推到这里
    readonly property var stack: StackView.view
    readonly property bool active: StackView.status === StackView.Active

    WizardModel {
        id: account
        // 读到“没登录”就走向导；只推一次，向导里点“打开设备列表”回来后不再推
        property bool shown: false
        onChanged: {
            if (known && !loggedIn && !shown && shell.active) {
                shown = true
                shell.stack.push("qrc:/onedesk/pages/WizardPage.qml")
            }
        }
    }

    HostModel {
        id: host
        active: shell.active
    }

    SessionLayer {
        stack: shell.stack
    }

    Sidebar {
        id: side
        compact: shell.width < Theme.breakMedium
        width: compact ? Theme.sizeSidebarCompact : Theme.sizeSidebar
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        current: shell.view
        selfName: devicesPage.model.selfName
        address: account.address
        host: host
        updateAvailable: settingsPage.about.updateVersion !== ""
        onNavigated: v => shell.view = v
    }

    StackLayout {
        id: pages
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: side.right
        anchors.right: parent.right
        currentIndex: shell.view === "settings" ? 1 : shell.view === "shares" ? 2 : 0
        onCurrentIndexChanged: if (!reducedMotion) pageReveal.restart()

        NumberAnimation {
            id: pageReveal
            target: pages
            property: "opacity"
            from: 0.7
            to: 1
            duration: Theme.durationFast
            easing.type: Easing.OutCubic
        }

        DevicesPage {
            id: devicesPage
            onSettingsRequested: shell.view = "settings"
        }
        HostSettingsPage {
            id: settingsPage
            host: host
        }
        SharePage {
            selfName: devicesPage.model.selfName
        }
    }
}
