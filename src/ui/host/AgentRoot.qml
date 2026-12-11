// 后台模式的根（onedesk --agent，design.md 3b「后台模式 Agent」）：没有主窗口，按 AgentModel 显示被控提示条和右上角的通知。
// 根直接是提示条窗口：Window 若嵌在没有窗口的 Item 里，Qt 会一直等“父窗口”显示，提示条永远出不来（K-01 实测踩过）。
// 通知（K-10、K-12）：掉线、组网登录快过期（R-013）、有新版本（R-014）和本人 iPhone 请求配对（R-019）都进 NoticeStack；它是另一个顶层窗口，
// 写在提示条里面但不跟着提示条显示隐藏（见 NoticeStack.qml）。
// 允许弹窗（AllowPrompt，K-06，R-006）同样是另一个顶层窗口，有等回答的请求时显示。发送浮窗（FileDropPad，R-031）也是，会话中显示。
// 防窥画面（PrivacyCover，R-037）每块屏幕一个，被控时盖住屏幕；它盖上后把提示条、弹窗、浮窗、通知再提到它上面，
// 电脑前的人仍然看得到“谁在控制”和「断开」（R-012 提示条必须看得到）。
import QtQuick
import QtCore
import onedesk.app

ControlBanner {
    id: root

    AgentModel {
        id: agent
        onDrawRequested: root.redrawAndReport()
        onNoticeArrived: (kind, title, text, link) => notices.add(kind, title, text, link)
    }

    AllowPrompt {
        id: prompt
        agent: agent
    }

    FileDropPad {  // 被控时拖文件发给控制端（R-031）
        id: pad
        agent: agent
    }

    /// 这次会话开着防窥模式（本机设置，默认开）：会话开始时读一次，和发送浮窗读开关的时机一样
    property bool privacyOn
    /// 已经为哪个请求读过开关
    property string privacySeenId

    Settings {
        id: prefs
        category: "host"
    }
    Connections {
        target: agent
        function onChanged() {
            if (agent.requestId === root.privacySeenId)
                return
            root.privacySeenId = agent.requestId
            prefs.sync()
            root.privacyOn = String(prefs.value("privacyCover", true)) !== "false"
        }
    }
    Instantiator {  // 每块屏幕一张防窥画面
        model: Qt.application.screens
        delegate: PrivacyCover {
            objectName: "privacyCover"  // 后台模式的 C++ 按这个名字排除出屏幕采集（onedeskui.cpp）
            screen: modelData
            active: agent.bannerVisible && root.privacyOn
            onShownChanged: if (shown) raiseOthers.restart()
        }
    }
    Timer {  // 防窥画面盖上后，把要给电脑前的人看的窗口提到它上面
        id: raiseOthers
        interval: 1
        onTriggered: {
            root.raise()
            prompt.raise()
            pad.raise()
            notices.raise()
        }
    }

    NoticeStack {
        id: notices
        onSettingsRequested: agent.openSettings()
    }

    visible: agent.bannerVisible
    who: agent.who
    fromDevice: agent.fromDevice
    reconnecting: agent.reconnecting
    onShown: agent.bannerShown()
    onDisconnectRequested: agent.endSession()
}
