// 显示器面板里的「显示缩放」（R-044，DisplayMenu 用）：正在看的那块屏幕能选的几档，点一下就让对方电脑改成那一档。
// 几档全摊开，不用下拉框：工具条是一个刚好包住内容的小窗，下拉的浮层超出它就被切掉；下拉框按上下键还会当场换项，
// 按一下就改一次对方的电脑。
// 打勾的永远是对方报来的现值：点了以后不先换勾，等对方改完、把新的清单推过来才换。文字取自 errors.md「串流窗口」。
pragma ComponentBehavior: Bound
import QtQuick
import meridiandesk.theme
import "../base"

Column {
    id: root

    /// 能选的几档，从小到大（SessionModel.displays 里那块屏幕的 scaleSteps）：
    /// [{ text, isCurrent, isRecommended, percent, looksLikeWidth, looksLikeHeight }]
    property var steps: []
    /// 正在等对方改完：各档不能点
    property bool busy
    /// 点了一档，step 是 steps 里的那一项
    signal picked(var step)

    spacing: Theme.space2
    Accessible.role: Accessible.Grouping
    Accessible.name: title.text

    Item {
        width: parent.width
        height: Math.max(title.implicitHeight, waiting.implicitHeight)
        Text {
            id: title
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("显示缩放")
            color: Theme.streamText
            font.family: Theme.fontFamily
            font.pixelSize: Theme.fontBody
            font.weight: Theme.weightSemibold
        }
        OdStatus {
            id: waiting
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            visible: root.busy
            onGlass: true
            kind: "busy"
            text: qsTr("请稍候…")
        }
    }

    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("改的是对方电脑，断开后自动改回去")
        color: Theme.streamText
        opacity: 0.65
        font.family: Theme.fontFamily
        font.pixelSize: Theme.fontCaption
    }

    Flow {
        width: parent.width
        spacing: Theme.space2

        Repeater {
            // 按个数建、不按数组建：改完后对方推来新清单，按数组建会把按钮全部重建，键盘焦点就丢了
            model: root.steps.length
            OdButton {
                id: chip
                required property int index  // 第几档
                /// 这一档。档数变少时（换到档数少的屏幕），多出来的按钮先收到新清单、随后才被删，那一下取不到自己的档
                readonly property var scaleStep: root.steps[index] || { text: "", isCurrent: false, isRecommended: false }
                kind: "hud"
                small: true
                enabled: !root.busy
                checked: chip.scaleStep.isCurrent
                text: !chip.scaleStep.isRecommended ? chip.scaleStep.text
                    : (chip.scaleStep.percent > 0 ? qsTr("%1（推荐）") : qsTr("%1（默认）")).arg(chip.scaleStep.text)
                Accessible.role: Accessible.RadioButton
                Accessible.checkable: true
                Accessible.checked: chip.checked
                onClicked: root.picked(chip.scaleStep)
            }
        }
    }
}
