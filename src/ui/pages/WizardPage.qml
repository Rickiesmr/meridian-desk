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

    Rectangle {
        anchors.fill: parent
        color: Theme.card
    }

    // 左侧步骤
    Column {
        id: steps
        anchors.left: parent.left
        anchors.top: parent.top
        anchors.margins: Theme.space6
        width: Theme.sizeSidebar - Theme.space6 * 2
        spacing: Theme.space3

        Text {
            text: qsTr("一体远控")
            color: Theme.text1
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontTitle3
            font.weight: Theme.weightBold
            bottomPadding: Theme.space3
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
                    width: Theme.space6
                    height: width
                    radius: width / 2
                    color: stepRow.index < page.step ? Theme.green : stepRow.index === page.step ? Theme.accent : Theme.field
                    Text {
                        anchors.centerIn: parent
                        text: stepRow.index < page.step ? "✓" : stepRow.index + 1
                        color: stepRow.index <= page.step ? Theme.textOnAccent : Theme.text2
                        font.family: Theme.fontFamily
                        font.pixelSize: Theme.fontFootnote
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
        anchors.left: steps.right
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.leftMargin: Theme.space8
        anchors.rightMargin: Theme.space8
        anchors.topMargin: Theme.space10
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
}
