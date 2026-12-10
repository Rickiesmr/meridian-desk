// 首次向导右边的内容（design.md 3b WizardSteps；R-002 登录组网、R-003 允许被控）：每一步的标题、说明、操作和底部按钮。
// 直接拿 WizardModel、HostModel 读状态和登录、拨开关；换步由 WizardPage 决定（它还管左边的步骤条）。
// 允许被控这一步和本机设置用同一份权限清单，授权后不用重启软件。
import QtQuick
import onedesk.theme
import onedesk.app
import "../base"

Column {
    id: root

    /// 当前第几步：0 欢迎、1 登录组网、2 允许被控、3 完成
    property int step: 0
    /// 账号和登录进度
    required property WizardModel account
    /// 允许被控和权限（第 3 步的小结和“继续”能不能点要看它）
    required property HostModel host
    /// 第 2 步的内容（允许被控卡片）由页面放进来：它属于 host 模块，业务组件不跨模块引用
    default property alias allowStep: allowSlot.data
    /// 点了“开始 / 继续 / 打开设备列表”，且这一步允许往下走
    signal next()
    /// 点了“上一步”
    signal back()
    /// 允许被控那一步点了“先不开”
    signal skipAllowControl()

    readonly property bool mac: Qt.platform.os === "osx"
    /// 底部按钮行（上一步、继续…）：页面把它挪到右下角（原型 .wiz-main 的按钮贴底靠右），这里只管有哪些按钮
    readonly property Item actions: nav

    spacing: Theme.space4

    Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: Theme.text1
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontTitle1 + 4
        font.weight: Theme.weightSemibold
        text: [qsTr("在你的电脑之间远程控制"), qsTr("登录组网"), qsTr("要让你的其他电脑控制这台吗？"), qsTr("可以用了")][root.step]
    }

    Text {
        width: parent.width
        wrapMode: Text.Wrap
        color: Theme.text2
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontBody
        lineHeight: 1.3
        text: [
            qsTr("Meridian Desk自带组网和远程控制：装好、用 Tailscale 账号登录，你的其他电脑就会出现在列表里，点一下就能控制。不用另装别的软件，不用输配对码。"),
            qsTr("组网把你的电脑连成一个虚拟局域网，每台电脑一个固定地址，不管在家还是在外面都能互相找到。"),
            qsTr("打开后，你账号下的其他电脑能直接控制这台；你分享给别人后，别人第一次连要有人在这台电脑前点「允许」。被控时屏幕上会一直有提示条，随时能断开。"),
            qsTr("你的电脑都在「设备」里。点一台，再点「连接」就能控制它。")
        ][root.step]
    }

    // 第 0 步：官方 Tailscale 客户端开着时先退出（D-11）
    OdCallout {
        visible: root.step === 0 && root.account.officialClientRunning
        tone: Theme.orange
        title: qsTr("这台电脑开着 Tailscale 官方客户端")
        body: root.mac ? qsTr("Meridian Desk自带组网，和官方客户端同时开会抢同一个网络。请先退出官方客户端（菜单栏的 Tailscale 图标 → Quit），退出后这里会自动继续。")
                       : qsTr("Meridian Desk自带组网，和官方客户端同时开会抢同一个网络。请先退出官方客户端（任务栏托盘的 Tailscale 图标 → Exit），退出后这里会自动继续。")
    }

    // 第 1 步：登录
    OdButton {
        visible: root.step === 1 && (root.account.loginState === WizardModel.Idle || root.account.loginState === WizardModel.Failed)
        kind: "primary"
        text: root.account.loginState === WizardModel.Failed ? qsTr("再试一次") : qsTr("用 Tailscale 账号登录")
        onClicked: root.account.login()
    }
    Text {
        width: parent.width
        visible: root.step === 1 && root.account.loginState === WizardModel.Idle
        wrapMode: Text.Wrap
        color: Theme.text3
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontFootnote
        text: qsTr("会在浏览器打开 Tailscale 的登录页，用 Google、微软、苹果或 GitHub 账号都行。家里每台电脑都登录同一个账号。")
    }
    OdCallout {
        visible: root.step === 1 && root.account.loginState === WizardModel.Waiting
        tone: Theme.accent
        title: qsTr("已在浏览器打开登录页")
        body: qsTr("在浏览器里登录并点「Connect」，完成后这里会自动继续。")
        linkText: qsTr("没看到浏览器？再打开一次")
        onLinkActivated: root.account.reopen()
    }
    OdCallout {
        visible: root.step === 1 && root.account.loginState === WizardModel.Failed
        tone: Theme.red
        title: qsTr("登录没完成")
        body: root.account.loginError
    }
    OdCallout {
        visible: root.step >= 1 && root.account.loginState === WizardModel.Ok
        tone: Theme.green
        title: qsTr("已登录：") + root.account.displayName
        body: qsTr("本机组网地址 ") + root.account.address
    }

    // 第 2 步：允许被控
    Column {
        id: allowSlot
        visible: root.step === 2
        width: parent.width
    }

    // 第 3 步：小结
    OdCallout {
        visible: root.step === 3
        tone: Theme.green
        title: root.host.allowControl ? qsTr("这台电脑：可被控") : qsTr("这台电脑：只用来控制别人")
        body: root.host.allowControl ? qsTr("以后要改，在侧栏的「本机设置」里改。")
                                     : qsTr("以后想让别的电脑控制它，在侧栏的「本机设置」里打开「允许被控」。")
    }

    Row {
        id: nav
        spacing: Theme.space3

        OdButton {
            visible: root.step === 2
            text: qsTr("先不开，以后在本机设置里开")
            onClicked: root.skipAllowControl()
        }
        OdButton {
            visible: root.step === 1 || root.step === 2
            text: qsTr("上一步")
            onClicked: root.back()
        }
        OdButton {
            kind: "primary"
            text: root.step === 0 ? qsTr("开始") : root.step === 3 ? qsTr("打开设备列表") : qsTr("继续")
            enabled: root.step === 0 ? !root.account.officialClientRunning
                   : root.step === 1 ? root.account.loginState === WizardModel.Ok
                   : root.step === 2 ? (!root.host.allowControl || root.host.permissionsOk)
                   : true
            onClicked: root.next()
        }
    }
}
