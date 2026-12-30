// 首次向导“允许被控”一步的卡片（design.md 3b PermissionList、WizardSteps；R-003）：开关 + 状态一句话 + 权限清单。
// 和本机设置页同一个 HostModel、同一个 PermissionList，状态文案照原型「首次向导」第 3 步。
import QtQuick
import meridiandesk.theme
import meridiandesk.app
import "../base"

OdSurface {
    id: card

    /// 允许被控和权限
    required property HostModel host
    /// 开关拨在哪边。先由页面拿着，点「继续」才真的打开（host.allowControl）：原来一进这一步就打开了，
    /// 用户还没选、甚至关掉窗口，这台电脑已经能被控（bugfix.md 2026-12-30）
    required property bool wanted
    /// 拨了开关
    signal toggled(bool on)

    height: allowCol.implicitHeight + Theme.space4 * 2

    Column {
        id: allowCol
        anchors.fill: parent
        anchors.margins: Theme.space4
        spacing: Theme.space3

        Item {
            width: parent.width
            implicitHeight: Math.max(allowTexts.implicitHeight, allowSw.implicitHeight)
            Column {
                id: allowTexts
                anchors.left: parent.left
                anchors.right: allowSw.left
                anchors.rightMargin: Theme.space4
                spacing: Theme.space1 / 2
                Text {
                    text: qsTr("允许被控")
                    color: Theme.text1
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontBody
                    font.weight: Theme.weightMedium
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    font.family: Theme.fontFamily
                    font.pixelSize: Theme.fontFootnote
                    color: card.host.error !== "" ? Theme.red : !card.wanted || !card.host.allowControl ? Theme.text2 : card.host.hostProblem === "" && card.host.permissionsOk ? Theme.green : Theme.orange
                    // 推流程序起不来时权限清单是旧的（它没回报过），先说起不来的原因（需求 003）
                    text: card.host.error !== "" ? card.host.error
                        : !card.wanted ? qsTr("关着：这台电脑只用来控制别人")
                        : !card.host.allowControl ? qsTr("点「继续」后打开，你的其他电脑就能控制它")
                        : card.host.hostProblem !== "" ? qsTr("状态：") + card.host.hostProblem
                        : card.host.permissionsOk ? qsTr("状态：可被控") : qsTr("状态：缺少权限，把下面的都授权")
                }
            }
            OdSwitch {
                id: allowSw
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                checked: card.wanted
                enabled: card.host.loaded
                accessibleName: qsTr("允许被控")
                onToggled: (on) => card.toggled(on)
            }
        }

        PermissionList {
            width: parent.width
            visible: card.wanted && card.host.allowControl  // 打开以后才查得到缺哪些权限
            items: card.host.permissions
            onGrantRequested: (name) => card.host.grant(name)
        }
    }
}
