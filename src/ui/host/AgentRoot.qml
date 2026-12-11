// 后台模式的根（onedesk --agent，design.md 3b「后台模式 Agent」）：没有主窗口，按 AgentModel 显示被控提示条和右上角的通知。
// 根直接是提示条窗口：Window 若嵌在没有窗口的 Item 里，Qt 会一直等“父窗口”显示，提示条永远出不来（K-01 实测踩过）。
// 通知（K-10、K-12）：掉线、组网登录快过期（R-013）、有新版本（R-014）和本人 iPhone 请求配对（R-019）都进 NoticeStack；它是另一个顶层窗口，
// 写在提示条里面但不跟着提示条显示隐藏（见 NoticeStack.qml）。
// 允许弹窗（AllowPrompt，K-06，R-006）同样是另一个顶层窗口，有等回答的请求时显示。发送浮窗（FileDropPad，R-031）也是，会话中显示。
import QtQuick
import onedesk.app

ControlBanner {
    id: root

    AgentModel {
        id: agent
        onDrawRequested: root.redrawAndReport()
        onNoticeArrived: (kind, title, text, link) => notices.add(kind, title, text, link)
    }

    AllowPrompt {
        agent: agent
    }

    FileDropPad {  // 被控时拖文件发给控制端（R-031）
        agent: agent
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
