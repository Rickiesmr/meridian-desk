.pragma library
// 认 Tailscale 分享邀请链接（R-029，用户 2026-12-11：复制到邀请链接时一键接受）。主界面每次剪贴板变了、或窗口回到前台时
// 拿剪贴板文字问这里；规则单独放成纯函数，验收测试（tests/acceptance/test_invite.py）用 Node 跑同一份文件。
// 链接格式来自 Tailscale API 文档 device-invites 的 inviteUrl：https://login.tailscale.com/admin/invite/<码>。

/// 点过「邀请别人控制」之后多久内，本机复制到的邀请链接算“自己要发出去的”（分享的人自己也要复制链接）
var ownWindowMs = 30 * 60 * 1000

// 2026-12-11 用户点一键接受后 Tailscale 页面报 “Failed to load invite”：链接格式没有官方文档（分享链接是测试功能），
// 为免把链接截短，码允许 . 和 ~、链接后面的 ?查询串原样带上，控制台新域名 console.tailscale.com 也认；
// 末尾的句号、逗号当作聊天标点去掉。
var pattern = /https:\/\/(?:login|console)\.tailscale\.com\/admin\/invite\/([A-Za-z0-9_.~-]+)(\?[^\s"'<>，。；）]*)?/

/// 看一段剪贴板文字里有没有邀请链接，返回 { kind, code, url }：
/// kind 是 "none"（没有，或这个码已经处理过）、"own"（本机 30 分钟内点过邀请，这是自己的链接）、"incoming"（别人发来的）。
/// handled 是上次处理过（接受或忽略）的码；ownAt、now 是毫秒时间戳，ownAt 为 0 表示没点过邀请。
function classify(text, handled, ownAt, now) {
    var m = pattern.exec(text || "")
    var code = m ? m[1].replace(/[.~]+$/, "") : ""
    var url = m ? m[0].replace(/[.,;:!?)]+$/, "") : ""
    if (!m || !code || code === handled)
        return { kind: "none", code: "", url: "" }
    var own = ownAt > 0 && now - ownAt <= ownWindowMs
    return { kind: own ? "own" : "incoming", code: code, url: url }
}
