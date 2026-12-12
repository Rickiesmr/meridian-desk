// 后台模式的通知栈（原型 .notifs；design.md 3b NoticeStack；R-013、R-019 配对提醒）：屏幕右上角一列卡片，
// 新的在下面，每张 12 秒后自己消失（原型 notify 的时长），× 可以先关掉。最多留 3 张，再来就挤掉最旧的。
// 按钮：快过期的打开 Tailscale 后台（link）；有新版本（K-12，R-014）、iPhone 请求配对的要去本机设置，发 settingsRequested。
// 自己是独立的顶层窗口（transientParent: null）：声明在提示条窗口里，但提示条大多数时候是隐藏的，
// 不这样设的话 Qt 要等“父窗口”显示了才显示它。无边框、总在最前、不进任务栏、不抢焦点。
import QtQuick
import QtQuick.Window
import meridiandesk.theme

Window {
    id: stack

    /// 弹一张通知。link 不为空时卡片上有“去后台关闭过期”之类的按钮，点了用浏览器打开
    function add(kind, title, text, link) {
        if (notices.count >= maxCards)
            notices.remove(0)
        notices.append({ kind: kind, heading: title, body: text, link: link })
    }

    /// 点了“去更新”“去输入 PIN”：要打开主窗口的本机设置
    signal settingsRequested()

    /// 最多同时几张
    readonly property int maxCards: 3

    transientParent: null
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | Qt.Tool | Qt.WindowDoesNotAcceptFocus
    property bool _q_macAlwaysShowToolWindow: true  /// Mac：程序不在前台时也显示（工具窗口默认会藏起来，后台模式从不在前台）
    color: "transparent"
    visible: notices.count > 0
    width: Theme.sizeNotice
    height: Math.max(1, column.implicitHeight)
    x: Screen.virtualX + Screen.desktopAvailableWidth - width - Theme.space4
    y: Screen.virtualY + Theme.space8

    ListModel { id: notices }

    Column {
        id: column
        width: parent.width
        spacing: Theme.space2 + 2

        Repeater {
            model: notices
            delegate: NoticeCard {
                id: card
                /// 在列表里的位置（关掉时按它删）
                required property int index
                /// offline / key_expiry / update / pin
                required property string kind
                /// 标题（模型里不叫 title、text：NoticeCard 自己有这两个属性，同名会遮住）
                required property string heading
                /// 正文
                required property string body
                /// 按钮打开的网址，可为空
                required property string link

                title: card.heading
                text: card.body
                linkText: card.kind === "update" ? qsTr("去更新")
                        : card.kind === "pin" ? qsTr("去输入 PIN")
                        : card.link === "" ? "" : card.kind === "key_expiry" ? qsTr("去后台关闭过期") : qsTr("打开")
                onLinkActivated: {
                    if (card.kind === "update" || card.kind === "pin")
                        stack.settingsRequested()
                    else
                        Qt.openUrlExternally(card.link)
                    notices.remove(card.index)
                }
                onDismissed: notices.remove(card.index)

                Timer {
                    interval: Theme.durationNoticeLife
                    running: true
                    onTriggered: notices.remove(card.index)
                }
            }
        }
    }
}
