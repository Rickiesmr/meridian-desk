// 首次向导（design.md 3b WizardPage / WizardSteps；R-002 登录组网、R-003 允许被控）。没登录组网时设备页自动推出它。
// 四步照原型：欢迎 → 登录组网 → 允许被控（可跳过）→ 完成。本页管左边的步骤条和换步，每步的内容在 wizard/WizardSteps。
import QtQuick
import QtQuick.Controls
import onedesk.theme
import onedesk.app
import "../host"
import "../wizard"

Item {
    id: page

    /// 当前第几步：0 欢迎、1 登录组网、2 允许被控、3 完成
    property int step: 0
    readonly property var stepNames: [qsTr("欢迎"), qsTr("登录组网"), qsTr("允许被控"), qsTr("完成")]

    WizardModel { id: accountModel }
    HostModel {
        id: hostModel
        active: page.step === 2 && page.StackView.status === StackView.Active
    }

    // 整窗盖住侧栏和设备页（原型 .wiz）：有窗口材质时半透明，材质透上来
    Rectangle {
        anchors.fill: parent
        color: windowMaterial ? Theme.window : Theme.windowSolid
    }

    // 左栏：标志 + 步骤（原型 .wiz-side；窗口窄于 Theme.breakMedium 时收起）
    Rectangle {
        id: side
        visible: page.width >= Theme.breakMedium
        width: visible ? Theme.sizeWizardSide : 0
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        color: Theme.sidebar
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.hairline }
    }

    Column {
        id: steps
        visible: side.visible
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.leftMargin: Theme.space5 + 2
        anchors.topMargin: Theme.space8 - 2
        width: side.width - Theme.space5 * 2
        spacing: Theme.space2 + 2

        Row {
            spacing: Theme.space2 + 2
            bottomPadding: Theme.space5
            Rectangle {
                width: Theme.sizeLogo
                height: width
                radius: Theme.radiusButton
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Theme.artScreen1 }
                    GradientStop { position: 1; color: Theme.artScreen2 }
                }
                Text {
                    anchors.centerIn: parent
                    text: qsTr("一")
                    color: Theme.textOnAccent
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontTitle3
                    font.weight: Theme.weightBold
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("一体远控")
                color: Theme.text1
                font.family: Theme.fontFamily
                font.pixelSize: Theme.fontTitle3 + 1
                font.weight: Theme.weightSemibold
            }
        }

        Repeater {
            model: page.stepNames
            delegate: Row {
                id: stepRow
                /// 这一步的名字
                required property string modelData
                /// 第几步
                required property int index
                spacing: Theme.space2
                Rectangle {
                    width: Theme.sizeStepDot
                    height: width
                    radius: width / 2
                    color: stepRow.index < page.step ? Theme.green : stepRow.index === page.step ? Theme.accent : "transparent"
                    border.width: stepRow.index > page.step ? 1 : 0
                    border.color: Theme.text3
                    Text {
                        anchors.centerIn: parent
                        text: stepRow.index < page.step ? "✓" : stepRow.index + 1
                        color: stepRow.index <= page.step ? Theme.textOnAccent : Theme.text2
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontCaption
                        font.weight: Theme.weightSemibold
                    }
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: stepRow.modelData
                    color: stepRow.index === page.step ? Theme.text1 : Theme.text2
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                    font.weight: stepRow.index === page.step ? Theme.weightSemibold : Theme.weightRegular
                }
            }
        }
    }

    WizardSteps {
        id: content
        anchors.left: side.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: Theme.space10 + Theme.space4
        anchors.rightMargin: Theme.space10 + Theme.space4
        anchors.topMargin: Theme.space10 + Theme.space2
        step: page.step
        account: accountModel
        host: hostModel

        AllowControlCard {
            width: parent.width
            host: hostModel
        }

        onBack: page.step -= 1
        onSkipAllowControl: {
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
            // 第 2 步默认打开「允许被控」（原型：向导里开关默认开着，跳过要明确点“先不开”）
            if (page.step === 1 && hostModel.loaded && !hostModel.allowControl) {
                hostModel.setAllowControl(true)
            }
            page.step += 1
        }
    }

    Item {  // 向导的按钮贴右下角（原型 .wiz-main 底部按钮行）；按钮本身在 WizardSteps 里
        id: actionsHolder
        width: childrenRect.width
        height: childrenRect.height
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.rightMargin: Theme.space10 + Theme.space4
        anchors.bottomMargin: Theme.space6
        Component.onCompleted: content.actions.parent = actionsHolder
    }
}
