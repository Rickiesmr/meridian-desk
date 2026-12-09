// 后台模式的根（onedesk --agent，design.md 3b「后台模式 Agent」）：没有主窗口，只按 AgentModel 显示被控提示条。
// 根直接是提示条窗口：Window 若嵌在没有窗口的 Item 里，Qt 会一直等“父窗口”显示，提示条永远出不来（K-01 实测踩过）。
// 允许弹窗（AllowPrompt）随 K-06 接，掉线和过期提醒的通知随 K-10 接（那时根改成 QtObject + 多个顶层 Window）；
// iPhone 请求配对的提醒（HostEvent.pin_requested，R-019）也随 K-10 的通知一起显示，现在主人在本机设置里看得到。
import QtQuick
import onedesk.app

ControlBanner {
    id: root

    AgentModel {
        id: agent
        onDrawRequested: root.redrawAndReport()
    }

    visible: agent.bannerVisible
    who: agent.who
    fromDevice: agent.fromDevice
    reconnecting: agent.reconnecting
    onShown: agent.bannerShown()
    onDisconnectRequested: agent.endSession()
}
