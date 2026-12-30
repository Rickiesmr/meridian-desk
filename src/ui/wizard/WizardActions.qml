// 首次向导的按钮行（design.md 3b WizardSteps；R-002、R-003）：上一步靠左，继续靠右，允许被控那步多一个“先不开”；
// 欢迎和完成没有上一步，主按钮加宽居中，和居中的主图、标题对齐。
// 原来是 WizardSteps 里的一行、运行时再搬到页面底部；2026-12-10 改成居中舞台后，搬过去的按钮在新布局里画不出来，
// 拆成独立组件由页面直接排在内容下面。“继续”能不能点的条件和原来一样。
import QtQuick
import meridiandesk.theme
import meridiandesk.app
import "../base"

Item {
    id: root

    /// 当前第几步：0 欢迎、1 登录组网、2 允许被控、3 完成
    property int step: 0
    /// 账号和登录进度（第 0、1 步的“继续”看它）
    required property WizardModel account
    /// 允许被控和权限（第 2 步的“继续”看它）
    required property HostModel host
    /// 允许被控的开关拨在开（还不一定生效，点「继续」才打开）
    property bool wanted: true
    /// 刚点「继续」去打开，正在等权限清单报回来
    property bool applying: false
    /// 点了“开始 / 继续 / 打开设备列表”
    signal next
    /// 点了“上一步”
    signal back
    /// 允许被控那一步点了“先不开”
    signal skipAllowControl

    readonly property bool alone: !(root.step === 1 || root.step === 2)
    implicitHeight: Theme.sizeButtonHeight

    OdButton {
        anchors.left: parent.left
        visible: root.step === 1 || root.step === 2
        text: qsTr("上一步")
        onClicked: root.back()
    }

    Row {
        // 用 x 而不是来回切 anchors：换步时把锚点改成 undefined，Row 会留在旧位置压住“上一步”
        x: root.alone ? (root.width - width) / 2 : root.width - width
        spacing: Theme.space3

        OdButton {
            visible: root.step === 2
            text: qsTr("先不开，以后在本机设置里开")
            onClicked: root.skipAllowControl()
        }
        OdButton {
            kind: "primary"
            width: root.alone ? Math.max(implicitWidth, Theme.sizeWizardHero * 1.4) : implicitWidth
            text: root.step === 0 ? qsTr("开始") : root.step === 3 ? qsTr("打开设备列表") : qsTr("继续")
            enabled: root.step === 0 ? !root.account.officialClientRunning
                   : root.step === 1 ? root.account.loginState === WizardModel.Ok
                   : root.step === 2 ? root.host.loaded && (!root.wanted || !root.host.allowControl || root.host.permissionsOk)
                   : true
            loading: root.step === 2 && root.applying
            onClicked: root.next()
        }
    }
}
