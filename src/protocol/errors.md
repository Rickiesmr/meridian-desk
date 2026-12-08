---
group: 001-一体化远控
num: 3d
title: 错误码与状态标签
summary: 设备间协议、本机 IPC、推流控制通道共用的错误码，以及设备列表状态标签和界面文字的对应。界面按错误码显示中文，代码里不写死文字。
---

## 流程图

```mermaid
flowchart LR
    A["组网服务返回错误码"]:::start --> B{"可重试？"}:::decide
    B -->|是| C["界面给“再试一次”"]:::step
    B -->|否| D["界面写清要谁做什么"]:::step
```

规则见 `docs/standards/api.md`：每个请求都有错误码；新增错误码只加不改。文字里的 `{}` 由 `detail` 填。

怎么带：设备间协议的一元调用失败时，错误码放在 gRPC status 的 `google.rpc.ErrorInfo.reason`；流式调用（`RequestControl`）放在 `Refused.code`、`Ended.code`；本机 IPC 放在 `Result.code`。版本过旧不走错误码：`Hello` 照常成功，回复里的 `min_app_version` 不为空即表示不兼容。

## 错误码

| 错误码 | 界面文字 | 可重试 | 谁会返回 | 需求 |
|---|---|---|---|---|
| `BUSY` | 正在被 {} 控制 | 稍后 | RequestControl | R-006 第 4 条 |
| `DENIED` | 对方拒绝 | 是 | RequestControl（等提示条时点了断开也回它） | R-006 第 2 条 |
| `NO_ANSWER` | 无人响应 | 是 | RequestControl | R-006 第 2 条 |
| `CANCELED` | 已取消请求 | 是 | RequestControl | — |
| `NOT_OPEN` | 未开放控制 | 否 | RequestControl | R-004 |
| `MISSING_PERMISSION` | 那台电脑缺少系统权限 | 否 | RequestControl | R-003 |
| `WAITING_LOGIN` | 等待本机登录 | 登录后 | RequestControl | R-011 |
| `VERSION_TOO_OLD` | 版本过旧，需升级到 ≥ {} | 否 | 由 Hello 的 min_app_version 推出，只作状态标签 | R-017、D-14 |
| `PERMISSION_DENIED` | 无权操作 | 否 | RemoteRestart、FallbackPlan、SwitchDisplay | R-006 第 6 条 |
| `CONSOLE_ONLY` | 要在这台电脑前操作 | 否 | 本机 IPC 危险操作 | 单向门 U-7 |
| `IN_SESSION` | 正在被控制，结束后再改 | 稍后 | 本机 IPC 危险操作；本机被非本人控制时的 Connect、RemoteRestart、FallbackPlan | 单向门 U-7、U-10 |
| `BANNER_FAILED` | 被控端提示条没能显示，为安全起见没有连接 | 是 | RequestControl、RequestControl 的 Ended | R-012、单向门 U-4 |
| `HOST_ABNORMAL` | 推流服务异常 | 远程重启后 | RequestControl | R-009 |
| `RECONNECT_TIMEOUT` | 60 秒内没能重新连上 | 是 | 串流窗口；RequestControl 的 Ended | R-018 |
| `FALLBACK_OFF` | 那台电脑没开启兜底远程桌面 | 否 | 不是错误码：FallbackPlanReply.kind = off 时界面显示这句 | R-010 |
| `FALLBACK_UNSUPPORTED` | 不支持：系统没有远程桌面服务 | 否 | 不是错误码：FallbackPlanReply.kind = unsupported 时界面显示这句 | R-010 |
| `PIN_WRONG` | PIN 不正确 | 是 | SubmitPairingPin | R-019 |
| `ENDED_BY_HOST` | 对方断开了控制 | 是 | RequestControl 的 Ended | R-012 |
| `SHARE_REVOKED` | 分享已收回 | 否 | RequestControl 的 Ended | R-006 第 5 条 |
| `RATE_LIMITED` | 请求太频繁，稍后再试 | 稍后 | RequestControl | 安全设计 |
| `GRANT_INVALID` | 放行已失效，请重新连接 | 是 | AuthorizeStream、RequestControl 的 Ended（放行码 60 秒没用） | 安全设计 |
| `TOO_LARGE` | 复制的内容太大，只同步了前 1 MB | 否 | 不是错误码：发送方截断时（ClipboardText.truncated）自己的界面显示这句 | 单向门 U-9 |
| `NOT_IN_SESSION` | 没有进行中的会话 | 否 | PushClipboard（含不是会话另一端发来的）、SwitchDisplay | D-13 |
| `UNAVAILABLE` | 连不上那台电脑的一体远控 | 是 | 所有设备间请求 | — |
| `INTERNAL` | 出了点问题，日志已记下；重试或重启一体远控 | 是 | 所有 | — |

## 状态标签

`ipc.Device.label` 的取值，和设备列表上显示的文字一一对应（驱动层 `Row.label`、术语表）。正常时标签为空，连接方式单独放在 `ipc.Device.link`（驱动层 `Row.connection`：“直连” / “中继”）。

| 取值 | 界面文字 | 能连接 |
|---|---|---|
| （空） | 正常，列表上显示连接方式：`Link.kind` 为 direct 时“直连 {延迟} 毫秒”，relay 时“中继 {延迟} 毫秒” | 是 |
| `offline` | 离线（“几天前在线”放在第二行和检查器里；FileVault 的 Mac 在检查器加“需要本机解锁”说明） | 否 |
| `not_open` | 未开放控制 | 否 |
| `busy` | 正在被 {} 控制（{} 取 `Device.controlled_by`） | 否 |
| `waiting_login` | 等待本机登录 | 否 |
| `host_abnormal` | 推流服务异常 | 否（可远程重启） |
| `version_too_old` | 版本过旧，需升级到 ≥ {}（`Device.upgrade_self` 为真时检查器写“本机需要升级”） | 否 |
| `missing_permission` | 缺少权限 | 否 |
| （本机行） | 不用标签，`Device.is_self` 为真，列表标“本机”，状态写可被控 / 缺少权限 / 未开放控制 | 否 |
