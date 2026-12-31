// 检查器底部的按钮（原型 .cta 和“更多操作”菜单）：主按钮占满左边，右边是次要按钮和“···”。
// 本机：“打开本机设置”。推流服务异常的自己的电脑：“远程重启服务”（R-009）+“兜底远程桌面”（R-010）。
// 其他：“连接”（分享来的写“请求控制”，R-006），连接中变成“取消连接”、连上后变成“切到画面”和“断开连接”（用户 2026-12-29：“要做个断链功能，不然遇到卡机就一直在正在连接中”），中继时多一个“查看原因”；“···”里是“重新检测”（R-008），
// 自己的电脑还有“远程重启服务”“用兜底远程桌面连接”（只有电脑主人能用，R-006 第 6 条）。
import QtQuick
import QtQuick.Controls
import meridiandesk.theme
import "../base"

Row {
    id: root

    /// DevicesModel.device()
    property var device: ({})
    /// 正在进行的操作：recheck / restart / fallback
    property string acting
    /// 正在连这台，或已经连上：主按钮换成取消、断开
    property bool connecting: false
    /// 已经连上
    property bool connected: false
    /// 正在等别的电脑放行：先不能点连接
    property bool blocked: false
    /// “查看原因”展开着（中继的处理步骤）
    property bool whyShown: false

    /// 点了“连接 / 请求控制”
    signal connectRequested()
    /// 点了“切到画面”：正在控制的这台换到前面（specs/006 R-603）
    signal showRequested()
    /// 点了“取消连接 / 断开连接”
    signal cancelRequested()
    /// 菜单里点了“重新检测”
    signal recheckRequested()
    /// 点了“远程重启服务”
    signal restartRequested()
    /// 点了“兜底远程桌面 / 用兜底远程桌面连接”
    signal fallbackRequested()
    /// 本机点了“打开本机设置”
    signal settingsRequested()

    readonly property bool self: !!device.isSelf
    onConnectingChanged: if (connecting) guard.restart()
    /// 刚点完“连接”的一小会儿不认取消：双击的第二下会落在换过字的按钮上
    Timer { id: guard; interval: Theme.durationFast * 2 }
    readonly property bool broken: !!device.hostAbnormal && !!device.canRestart
    readonly property var menuItems: [
        device.online ? { key: "recheck", text: qsTr("重新检测"), hint: qsTr("重新 ping 一次，看能不能改成直连") } : null,
        device.canRestart && !broken ? { key: "restart", text: qsTr("远程重启软件"), hint: qsTr("重启那台电脑上的 Meridian Desk，不重启电脑") } : null,
        device.canRestart ? { key: "fallback", text: qsTr("用兜底远程桌面连接"), hint: qsTr("推流服务修不好时用系统自带的远程桌面") } : null
    ].filter(x => x)

    spacing: Theme.space2

    OdButton {
        id: main
        width: root.width - (second.visible ? second.width + root.spacing : 0) - (more.visible ? more.width + root.spacing : 0)
        kind: root.connecting && !root.connected ? "normal" : "primary"
        text: root.connected ? qsTr("切到画面") : root.connecting ? qsTr("取消连接")
            : root.self ? qsTr("打开本机设置") : root.broken ? qsTr("远程重启软件")
            : root.device.group === "shared" ? qsTr("请求控制") : qsTr("连接")
        enabled: root.connecting || root.self || root.broken || (!!root.device.canConnect && !root.blocked)
        loading: root.connecting ? guard.running && !root.connected : root.broken && root.acting === "restart"
        onClicked: root.connected ? root.showRequested() : root.connecting ? root.cancelRequested() : root.self ? root.settingsRequested() : root.broken ? root.restartRequested() : root.connectRequested()
    }

    OdButton {
        id: second
        visible: root.connected || root.broken || (!root.self && root.device.linkKind === "relay")
        text: root.connected ? qsTr("断开连接") : root.broken ? qsTr("兜底远程桌面") : (root.whyShown ? qsTr("收起原因") : qsTr("查看原因"))
        loading: !root.connected && root.broken && root.acting === "fallback"
        onClicked: root.connected ? root.cancelRequested() : root.broken ? root.fallbackRequested() : root.whyShown = !root.whyShown
    }

    OdButton {
        id: more
        visible: !root.self && root.menuItems.length > 0
        text: "···"
        accessibleName: qsTr("更多操作")
        enabled: root.acting === ""  // 重新检测、重启进行中：等它做完（结果写在检查器里）
        onClicked: menu.open()

        Popup {
            id: menu
            y: -height - Theme.space2
            x: more.width - width
            padding: Theme.space1 + 1
            modal: false
            focus: true
            background: OdSurface { lift: 3; radius: Theme.radiusButton }
            contentItem: Column {
                Repeater {
                    model: root.menuItems
                    delegate: Rectangle {
                        id: item
                        /// menuItems 里的一项：{ key, text, hint }
                        required property var modelData
                        // 原型菜单最窄 220（和侧栏一样宽），各项一样宽，高亮对齐
                        width: Math.max(Theme.sizeSidebar, title.implicitWidth + Theme.space6, hint.implicitWidth + Theme.space6)
                        height: title.implicitHeight + hint.implicitHeight + Theme.space3
                        radius: Theme.radiusControl - 2
                        color: area.containsMouse || activeFocus ? Theme.accent : "transparent"
                        activeFocusOnTab: true
                        Accessible.role: Accessible.MenuItem
                        Accessible.name: modelData.text
                        Accessible.onPressAction: item.pick()
                        Keys.onReturnPressed: item.pick()
                        function pick() {
                            menu.close()
                            if (modelData.key === "recheck") root.recheckRequested()
                            else if (modelData.key === "restart") root.restartRequested()
                            else root.fallbackRequested()
                        }
                        Column {
                            anchors.left: parent.left
                            anchors.leftMargin: Theme.space2 + 2
                            anchors.verticalCenter: parent.verticalCenter
                            Text {
                                id: title
                                text: item.modelData.text
                                color: area.containsMouse || item.activeFocus ? Theme.textOnAccent : Theme.text1
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontBody
                            }
                            Text {
                                id: hint
                                text: item.modelData.hint
                                color: area.containsMouse || item.activeFocus ? Theme.selectionSub : Theme.text2
                                font.family: Theme.fontFamily
                                font.pixelSize: Theme.fontCaption - 0.5
                            }
                        }
                        MouseArea {
                            id: area
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            onClicked: item.pick()
                        }
                    }
                }
            }
        }
    }
}
