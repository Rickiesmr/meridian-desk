// 剪贴板识别邀请链接（R-029「远程协助剪贴板识别」，默认开）：剪贴板变了、或主窗口回到前台时，用 invite.js 判断
// 剪贴板里是不是 Tailscale 分享邀请链接，是就从顶上滑下 InviteBanner。处理过（接受或忽略）的码记在本机，不再提示。
// 自己点「邀请别人控制」后 30 分钟内复制到的链接算自己要发出去的，只提示“已复制”（分享的人也要复制链接）。
// 开关、处理过的码、上次点邀请的时间都用 QtCore Settings 记在本机（category "share"）。
import QtCore
import QtQuick
import meridiandesk.app
import "invite.js" as Invite

Item {
    id: root

    /// 「远程协助剪贴板识别」开关（本机设置页绑它）
    property alias enabledPref: prefs.clipboardInvite

    /// 分享管理页点了「邀请别人控制」：记下时间，之后 30 分钟复制到的链接算自己的
    function markOwnShare() {
        prefs.ownShareAt = Date.now()
    }

    Settings {
        id: prefs
        category: "share"
        /// 识别开关，默认开（用户 2026-12-11 列的设置项）
        property bool clipboardInvite: true
        /// 上次处理过的邀请码
        property string handledInvite: ""
        /// 上次点「邀请别人控制」的时间（毫秒），0 = 没点过
        property real ownShareAt: 0
    }

    ClipboardWatch {
        id: clip
        onTextChanged: root.check()
    }

    Connections {
        target: Qt.application
        function onStateChanged() {
            if (Qt.application.state === Qt.ApplicationActive)
                root.check()
        }
    }

    /// 剪贴板里认到的邀请：{ kind, code, url }，kind 为 "none" 时横幅收起
    property var found: ({ kind: "none", code: "", url: "" })

    function check() {
        if (!prefs.clipboardInvite)
            return
        const r = Invite.classify(clip.text, prefs.handledInvite, prefs.ownShareAt, Date.now())
        if (r.kind !== "none")
            found = r
    }

    function finish() {
        prefs.handledInvite = found.code
        found = { kind: "none", code: "", url: "" }
    }

    InviteBanner {
        mode: root.found.kind === "none" ? "" : root.found.kind
        onAcceptRequested: {
            Qt.openUrlExternally(root.found.url)
            root.finish()
        }
        onDismissed: root.finish()
    }
}
