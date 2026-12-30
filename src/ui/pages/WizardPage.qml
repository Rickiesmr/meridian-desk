// 首次向导（design.md 3b WizardPage / WizardSteps；R-002 登录组网、R-003 允许被控）。没登录组网时设备页自动推出它。
// 四步照原型：欢迎 → 登录组网 → 允许被控（可跳过）→ 完成。本页管布局和换步，左栏在 wizard/WizardRail，
// 主图在 wizard/WizardHero，每步的文字、操作和按钮在 wizard/WizardSteps。
// 2026-12-10 用户把窗口放大后看到内容挤在左上角、下面一大片空白：主图、标题、说明、操作和按钮排成一列（宽度有上限），
// 在右边上下左右居中；窗口再大也只是四周留白均匀，不会把内容拉散，按钮也不会和内容隔开一大段。换步时旧内容向一侧淡出、
// 新内容从另一侧滑入，打开向导时整块浮上来；系统关了动画（reducedMotion）时直接切换。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import meridiandesk.app
import "../host"
import "../wizard"

Item {
    id: page

    /// 当前第几步：0 欢迎、1 登录组网、2 允许被控、3 完成
    property int step: 0
    /// 正在显示的一步：换步动画淡出到一半时才换成 step
    property int shown: 0
    /// 换步方向：1 往后、-1 往回
    property int direction: 1
    /// 允许被控的开关拨在哪边：默认开着（原型），点「继续」才真的打开
    property bool wantControl: true
    /// 刚点「继续」去打开，等着看权限齐不齐：齐了自动到下一步（Windows 一两秒），不齐留在这一步列出来（Mac 要去系统设置）
    property bool applying: false

    /// 打开生效了、权限也齐：往下走。服务不让开（不在电脑前、存不上）就停下，卡片上写着原因
    function finishApplying() {
        if (hostModel.error !== "") applying = false
        if (applying && hostModel.allowControl && hostModel.permissionsOk) {
            applying = false
            step = 3
        }
    }
    Timer { interval: 6000; running: page.applying; onTriggered: page.applying = false }  // 权限每 2 秒报一次，三次还不齐就让用户看清单

    WizardModel { id: accountModel }
    HostModel {
        id: hostModel
        active: page.step === 2 && page.StackView.status === StackView.Active
        onChanged: page.finishApplying()
    }

    onStepChanged: {
        page.direction = page.step > page.shown ? 1 : -1
        if (reducedMotion) page.shown = page.step
        else swap.restart()
    }

    SequentialAnimation {
        id: swap
        ParallelAnimation {
            NumberAnimation { target: moving; property: "opacity"; to: 0; duration: Theme.durationFast * 0.6 }
            NumberAnimation { target: shift; property: "x"; to: -page.direction * Theme.space6; duration: Theme.durationFast * 0.6 }
        }
        ScriptAction { script: { page.shown = page.step; shift.x = page.direction * Theme.space10 } }
        ParallelAnimation {
            NumberAnimation { target: moving; property: "opacity"; to: 1; duration: Theme.durationSwap }
            NumberAnimation {
                target: shift
                property: "x"
                to: 0
                duration: Theme.durationSwap
                easing.type: Easing.BezierSpline
                easing.bezierCurve: Theme.springCurve
            }
        }
    }

    // 整窗盖住侧栏和设备页（原型 .wiz）：有窗口材质时半透明，材质透上来
    Rectangle {
        anchors.fill: parent
        color: windowMaterial ? Theme.window : Theme.windowSolid
    }

    WizardRail {  // 窗口窄于 Theme.breakMedium 时收起
        id: rail
        visible: page.width >= Theme.breakMedium
        width: visible ? Theme.sizeWizardSide : 0
        height: parent.height
        step: page.step
        names: [qsTr("欢迎"), qsTr("登录组网"), qsTr("允许被控"), qsTr("完成")]
    }

    Item {
        id: main
        anchors.left: rail.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.bottom: parent.bottom

        Item {
            id: stage
            anchors.centerIn: parent
            width: Math.min(Theme.sizeWizardStage, main.width - Theme.space10 * 2)
            height: main.height - Theme.space8 * 2
            transform: Translate { id: rise }

            Flickable {  // 内容比舞台高时（小窗口、权限清单长）可以滚，平时不动
                id: moving
                anchors.fill: parent
                contentHeight: Math.max(height, body.height)
                interactive: body.height > height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                transform: Translate { id: shift }

                Column {
                    id: body
                    width: moving.width
                    y: Math.max(0, (moving.height - height) / 2)
                    spacing: Theme.space6

                    WizardHero {
                        width: parent.width
                        step: page.shown
                        flowing: page.shown === 1 ? accountModel.loginState === WizardModel.Waiting
                               : page.shown === 2 && hostModel.allowControl
                        linked: page.shown === 1 ? accountModel.loginState === WizardModel.Ok
                              : page.shown === 2 && hostModel.allowControl && hostModel.permissionsOk
                    }

                    WizardSteps {
                        id: content
                        width: parent.width
                        step: page.shown
                        account: accountModel
                        host: hostModel

                        AllowControlCard {
                            width: parent.width
                            host: hostModel
                            wanted: page.wantControl
                            onToggled: on => {
                                page.wantControl = on
                                page.applying = false
                                if (!on && hostModel.allowControl) hostModel.setAllowControl(false)  // 关马上生效
                            }
                        }
                    }

                    Item { width: 1; height: Theme.space2 }  // 按钮和内容之间多空一点

                    WizardActions {  // 紧跟在内容下面：有上一步时上一步靠左、继续靠右，没有时继续居中
                        id: actions
                        width: parent.width
                        step: page.shown
                        account: accountModel
                        host: hostModel
                        wanted: page.wantControl
                        applying: page.applying
                        onBack: { page.applying = false; page.step -= 1 }
                        onSkipAllowControl: {
                            page.applying = false
                            page.wantControl = false
                            if (hostModel.allowControl) {
                                hostModel.setAllowControl(false)
                            }
                            page.step = 3
                        }
                        onNext: {
                            if (page.step === 3) {
                                page.StackView.view.pop()
                                return
                            }
                            if (page.step === 2 && page.wantControl && !hostModel.allowControl) {
                                page.applying = true
                                hostModel.setAllowControl(true)
                                return
                            }
                            page.step += 1
                        }
                    }
                }
            }
        }
    }

    // 打开向导时整块从下面浮上来
    Component.onCompleted: if (!reducedMotion) enter.start()
    ParallelAnimation {
        id: enter
        NumberAnimation { target: stage; property: "opacity"; from: 0; to: 1; duration: Theme.durationSlow }
        NumberAnimation {
            target: rise
            property: "y"
            from: Theme.space8
            to: 0
            duration: Theme.durationSlow
            easing.type: Easing.BezierSpline
            easing.bezierCurve: Theme.springCurve
        }
    }
}
