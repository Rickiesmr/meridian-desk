// 主窗口的首页（原型 .window 的两栏：侧栏 220 + 内容；窗口窄于 Theme.breakMedium 或用户点了收起时侧栏只剩图标 64）：
// 侧栏切“设备 / 分享管理 / 本机设置”（分享管理 K-06），右边显示选中的那一页。
// 还没登录组网时自动推出首次向导（R-002），盖住整个窗口；串流层（SessionLayer）放在这里，切页时不丢。
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import meridiandesk.theme
import meridiandesk.app
import "shell"
import "pages"
import "session"
import "share"

Item {
    // 主窗口已开着时后来者要切到本机设置，按这个名字找到这里（src/app/singlewindow.cpp）
    objectName: "shell"
    id: shell

    /// 当前页：devices / shares / settings。后台模式通知上点“去更新”拉起的主窗口一开始就是 settings（meridiandeskui.cpp startView）
    property string view: startView === "settings" ? "settings" : "devices"
    /// 根页面栈（MainWindow 的 stackView）：向导、串流页推到这里
    readonly property var stack: StackView.view
    readonly property bool active: StackView.status === StackView.Active

    WizardModel {
        id: account
        // 读到“没登录”就走向导；只推一次，向导里点“打开设备列表”回来后不再推。
        // 本机设置里「退出登录」成功后再推一次（R-042），用户在向导里换账号登录
        property bool shown: false
        function showWizardIfNeeded() {
            if (known && !loggedIn && !shown && shell.active) {
                shown = true
                shell.stack.push("qrc:/meridiandesk/pages/WizardPage.qml")
            }
        }
        onChanged: showWizardIfNeeded()
        onLoggedOut: {
            shown = false
            showWizardIfNeeded()
        }
    }

    // 侧栏收起 / 张开（用户 2026-12-11）：默认张开，记在本机，下次打开照旧
    Settings {
        id: prefs
        category: "shell"
        /// 侧栏收起了（只剩图标）；默认 false = 张开
        property bool sidebarCollapsed: false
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
        compact: prefs.sidebarCollapsed || shell.width < Theme.breakMedium
        canToggle: shell.width >= Theme.breakMedium
        onToggleRequested: prefs.sidebarCollapsed = !prefs.sidebarCollapsed
        width: compact ? Theme.sizeSidebarCompact : Theme.sizeSidebar
        clip: true  // 宽度弹动时文字不伸到内容区
        Behavior on width {
            enabled: !reducedMotion
            NumberAnimation { duration: Theme.durationSelect; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.springCurve }
        }
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.left: parent.left
        current: shell.view
        selfName: devicesPage.model.selfName
        selfBusy: devicesPage.model.selfBusy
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
            proxyTun: account.proxyTun
            officialClient: account.officialClientRunning
            onSettingsRequested: shell.view = "settings"
        }
        HostSettingsPage {
            id: settingsPage
            host: host
            invites: invites
            account: account
        }
        SharePage {
            selfName: devicesPage.model.selfName
            address: account.address
            host: host
            onInviteOpened: invites.markOwnShare()
        }
    }

    InviteWatcher {  // 复制到分享邀请链接时，内容区顶上滑下“收到远程协助邀请”（R-029）
        id: invites
        anchors.fill: pages
    }
}
