---
group: 001-一体化远控
num: 3
order: 2
title: 设计文档
summary: 三个进程各管一摊：组网服务（Go，以 root / SYSTEM 运行）是授权、会话和本机数据的唯一主人；推流进程（Sunshine 分叉）每次开流都问组网服务能不能放行；主界面（moonlight-qt 分叉）只通过本机 IPC 读写。设备之间用自己的设备间协议（protobuf，组网地址上的 TCP 47910），身份只认组网给出的 WhoIs。被控提示条“先显示、再推流”。
卡口: 原型（已通过）、单向门
---

## 流程图

```mermaid
flowchart LR
    U["控制端的人"]:::start --> UI["主界面 onedesk<br/>（控制端）"]:::step
    UI -->|本机 IPC| S1["组网服务<br/>（控制端）"]:::step
    S1 -->|设备间协议 TCP 47910<br/>经组网，WhoIs 认人| S2["组网服务<br/>（被控端）"]:::step
    S2 --> G{"准入：本人 / 总是允许 /<br/>弹窗允许 / 忙 / 拒绝"}:::decide
    G -->|放行| A["被控端主界面后台<br/>先显示提示条"]:::step
    A --> H["推流进程<br/>（Sunshine 分叉）"]:::step
    H -->|每次开流问一次| S2
    H -->|画面声音| M["控制端串流窗口<br/>（moonlight 分叉）"]:::gate
```

主流程一句话：控制端主界面经本机 IPC 让自己的组网服务向对方组网服务“请求控制”；对方组网服务按准入规则放行，先让本机的主界面后台显示提示条，提示条确认显示后才给控制端发一次性的放行码，推流进程收到控制端的开流请求时再问一次组网服务，确认是刚放行的那台电脑（证书指纹 + 组网地址）才开始推流；之后这次会话里的再开流都认这一对。

## 背景与目标

实现 `spec.md` 的 R-001～R-019，技术栈见 ADR 0001（D-S2-1～D-S2-9），原型已在核验台通过（`prototype/index.html`，D-14、D-15）。本文件定：进程和模块的分工、每份数据的主人、主界面组件、本机数据文件、本机 IPC 和设备间协议、安全设计、单向门。验收测试（`tests/acceptance/`）在第 5 步按本文件的接口接驱动层。

## 不做什么

- 不做服务器端：没有自建控制服务器、没有账号系统（D-05）；组网、账号、跨人分享都用 Tailscale 官方的。
- 不在软件里存 Tailscale API 密钥（D-S2-6）：分享和收回分享在 Tailscale 后台完成，软件只打开对应页面、读组网状态。
- 不做文件传输、不做多人同时控制、不做手柄（spec「不做什么」）。
- 不改 Sunshine、moonlight-qt 的编解码和传输；我们的改动限定在授权挂钩、只监听组网地址、显示器切换、窗口外观（upstream 规范：小补丁集）。

## 整体结构

### 运行时三个进程，加主界面的“后台”模式

| 进程 | 来源 | 以谁的身份运行 | 职责 |
|---|---|---|---|
| 组网服务 `onedesk-svc` | 自写 Go + tailscaled 源码 | Win：SYSTEM 服务；Mac：root LaunchDaemon | 组网（内嵌 tailscaled）、守护推流进程、设备间协议、准入和会话、本机数据、防火墙规则、防睡眠 |
| 推流进程 `onedesk-host` | Sunshine 分叉 | Win：组网服务以 SYSTEM 拉进当前用户会话；Mac：登录用户的 LaunchAgent，由组网服务经 launchctl 拉起（单向门 U-11） | 采集画面声音、编码、推流；每次开流问组网服务能不能放行；推流服务端证书和私钥由组网服务经 `hostctl.GetServerIdentity` 下发，自己不存 |
| 主界面 `onedesk` | moonlight-qt 分叉 | 登录用户 | 窗口（设备列表、设置、分享管理、首次向导、串流窗口）；**后台模式**（开机登录后常驻菜单栏 / 托盘）负责被控提示条、允许连接弹窗、系统通知、剪贴板写入 |

主界面关掉窗口后仍以后台模式常驻（菜单栏 / 托盘图标），因为提示条和允许弹窗只能由登录用户会话里的程序画出来。

### 组网服务的模块和每份数据的主人

| 模块（`src/svc/`） | 职责 | 拥有的数据（只有它能写） |
|---|---|---|
| `net/` | 启动内嵌 tailscaled；读组网状态：设备、在线、直连 / 中继、过期时间、WhoIs | 无（组网状态的主人是 tailscaled） |
| `peer/` | 设备间协议的服务端和客户端；握手、版本兼容；发现哪些节点装了一体远控 | 对端缓存 `peers.json`：每个节点的握手结果、上次在线时间（重启后列表仍能显示离线的电脑） |
| `admission/` | 准入状态机：谁能控制、排队、60 秒超时、单会话、收回分享后清理 | 当前会话、请求队列（内存）；`trust.json` 的“总是允许”名单 |
| `daemon/` | 拉起、监控、重启推流进程（R-009，已有 `policy.go`） | 失败计数（内存，服务重启后清零） |
| `pairing/` | iPhone 输 PIN 配对；推流服务端证书和私钥 | `trust.json` 的已配对 iPhone；推流服务端身份（DPAPI 机器范围 / System 钥匙串） |
| `ipc/` | 给主界面和推流进程用的本机接口 | 无 |
| `config/` | 读写设置文件（已有 `store.go`） | `settings.json` |
| `guard/` | 防火墙规则（推流、设备间协议、兜底远程桌面只放行组网地址）、防睡眠 | 无（规则由设置和组网状态推出，启动时重建） |
| `history/` | 连接记录 | `history.jsonl` |
| `update/` | 检查新版本、下载、校验签名、调用安装器 | 无 |

主界面只拥有界面自己的偏好（`ui.json`：画质默认值、窗口位置）。推流进程不拥有任何授权数据：它的“已配对客户端”名单不再使用（证书挂钩见 3d）。

### 进程之间怎么说话

```mermaid
flowchart LR
    UIW["主界面窗口"]:::step -->|"ipc.Onedesk（命名管道 / Unix 套接字）"| SVC["组网服务"]:::start
    UIA["主界面后台模式"]:::step -->|"ipc.Onedesk.WatchHost"| SVC
    HOST["推流进程"]:::step -->|"ipc.HostCtl（另一个本机通道）"| SVC
    SVC -->|"peer.Peer（组网 TCP 47910）"| OTHER["其他电脑的组网服务"]:::branch
    SVC -->|"LocalAPI（进程内）"| TS["内嵌 tailscaled"]:::step
```

## 界面与组件（3a、3b）

原型：`prototype/index.html`（核验台「UI 核验」「功能核验」已通过）。组件按 `docs/standards/component.md` 三层，状态按 frontend 规范：设备、会话、分享这类“服务器状态”在 C++ 视图模型，展开、悬停这类界面状态在组件内部。

### 页面和组件树

```mermaid
flowchart TD
    W["MainWindow"]:::start --> SB["Sidebar（导航 + 本机卡片 AllowControlSwitch）"]:::step
    W --> DP["DevicesPage"]:::step
    W --> SP["SharePage"]:::step
    W --> HP["HostSettingsPage"]:::step
    W --> WZ["WizardPage"]:::step
    W --> SW["StreamWindow（moonlight SDL 窗口 + StreamToolbar）"]:::step
    DP --> DL["DeviceList → DeviceRow"]:::step
    DP --> IN["DeviceInspector → DeviceHero、ConnectionPath、LinkStats、RelayHelp、FallbackDialog"]:::step
    BG["后台模式 Agent"]:::start --> CB["ControlBanner"]:::step
    BG --> AP["AllowPrompt"]:::step
    BG --> NT["系统通知（系统 API）"]:::step
```

### 基础组件（`src/ui/base/`，设计系统已有样子）

`OdButton`（主 / 普通 / 文字 / 危险 / 危险实心，`loading`）、`OdStatus`（状态胶囊）、`OdSwitch`、`OdSegmented`、`OdListGroup` + `OdListRow`（系统设置式分组列表）、`OdTextField`（含 `error` 晃动）、`OdPinField`、`OdCheckbox`、`OdDialog`（顶部滑下的确认框）、`OdMenu`、`OdToast`、`OdSkeleton`、`OdEmptyState`、`OdCallout`（蓝 / 橙 / 红 / 绿提示块）、`OdCountdownBar`。**新增**：分享管理的“最近谁连过”表格 `OdTable`，3b 起补进样式页（设计系统里原写“3a 原型时补”，原型已画出样子）。

### 业务组件（属性、状态、数据来源、事件）

| 组件 | 目录 | 关键属性（类型，必填） | 自有状态 | 数据来源 | 事件 |
|---|---|---|---|---|---|
| `DeviceRow` | `devices/` | `device: DeviceItem`（必填）、`selected: bool` | 悬停 | `DevicesModel` 的一行 | `selectRequested()` |
| `DeviceInspector` | `devices/` | `device: DeviceItem`（必填） | 中继原因展开、更多菜单开关 | `DevicesModel.current` | `connectRequested()`、`requestControlRequested()`、`remoteRestartRequested()`、`fallbackRequested()`、`recheckRequested()` |
| `ConnectionPath` | `devices/` | `kind: enum{direct, relay, none}`、`relayName: string`、`reason: string` | 无（动画） | `DeviceItem.link` | 无 |
| `LinkStats` | `devices/` | `latencyMs: int`、`fps: int`、`mbps: real`、`samples: list<int>` | 数字递增动画 | `DeviceItem.link` | 无 |
| `RequestWaitCard` | `devices/` | `owner: string`、`secondsLeft: int`、`outcome: string`（`waiting` 或 `src/protocol/errors.md` 里 RequestControl 会返回的错误码） | 无 | `SessionModel.pending` | `cancelRequested()` |
| `FallbackDialog` | `devices/` | `result: FallbackResult`（矩阵结果：能连 / 要装 Windows App / 不支持 / 未开启 / 无权操作） | 无 | `ipc.FallbackPlan` 的返回 | `launchRequested()` |
| `StreamToolbar` | `session/` | `deviceName`、`link`、`displays: list`、`currentDisplay: int`、`quality: Quality`、`reconnecting: bool`、`secondsDown: int` | 画质面板开关 | `SessionModel` | `qualityChanged(Quality)`、`displaySwitchRequested(int)`、`disconnectRequested()` |
| `ReconnectOverlay` | `session/` | `secondsDown: int`、`ended: bool`、`reason: string` | 无 | `SessionModel` | `giveUpRequested()` |
| `ShareList` | `share/` | `shares: list<ShareItem>` | 无 | `ShareModel` | `alwaysAllowToggled(id, bool)`、`revokeRequested(id)` |
| `HistoryTable` | `share/` | `rows: list<HistoryItem>` | 无 | `ShareModel.history` | 无 |
| `PermissionList` | `host/` | `items: list<Permission>`（名字、已授权、说明） | 无 | `HostModel.permissions` | `grantRequested(name)` |
| `PairingPinBox` | `host/` | `paired: list<PairedPhone>` | 输入内容、出错提示 | `HostModel` | `pinSubmitted(string)`、`unpairRequested(id)` |
| `ControlBanner` | `host/`（后台模式） | `controller: string`（控制者显示名）、`fromDevice: string`、`since: datetime` | 计时 | `AgentModel.session` | `disconnectRequested()` |
| `AllowPrompt` | `host/`（后台模式） | `request: AdmissionRequest`、`queued: list<string>`、`secondsLeft: int` | “总是允许此人”勾选 | `AgentModel.asking` | `answered(requestId, allow: bool, always: bool)` |
| `WizardSteps` | `wizard/` | `step: int`、`officialClientRunning: bool`、`loginState: enum{idle, waiting, failed, ok}` | 无 | `WizardModel` | `next()`、`back()`、`loginRequested()`、`skipAllowControl()` |

### 视图模型（`src/app/<模块>/`，C++，只经 `src/app/ipc/` 调组网服务）

`DevicesModel`（订阅 `WatchDevices`）、`SessionModel`（控制端的请求和会话）、`ShareModel`（分享名单、总是允许、记录）、`HostModel`（本机设置、权限、配对、组网账号、关于、更新）、`WizardModel`、`AgentModel`（后台模式：订阅 `WatchHost`，驱动提示条和允许弹窗）。

### 界面状态和设计系统的对应

设备列表的加载 / 空 / 出错三态、检查器的 9 种状态、危险操作二次确认（收回分享、被控时关「允许被控」、退出登录、取消配对）都已在原型里，实现时照原型。一处和原型不同：原型把“离线，3 天前在线”写在状态胶囊里，实现时胶囊只写“离线”，“3 天前在线”放到第二行（验收测试 T-R011-3 要求状态标签就是“离线”）。文字以 `src/protocol/errors.md` 的错误码表和术语表为准。

## 数据模型（3c）

本项目没有服务器数据库（`docs/standards/database.md`）。本机数据是几份文件，每份一个主人，字段登记在 `docs/system/data-dictionary.md`。

### 实体和关系

```mermaid
erDiagram
    DEVICE ||--o| ONEDESK_INSTALL : "装了一体远控"
    PERSON ||--o{ DEVICE : "拥有（组网账号）"
    PERSON ||--o{ ALWAYS_ALLOW : "被本机总是允许"
    PERSON ||--o{ PAIRED_PHONE : "本机主人配对的 iPhone"
    DEVICE ||--o| PEER_CACHE : "上次握手结果"
    SESSION }o--|| DEVICE : "控制端"
    SESSION }o--|| PERSON : "控制者"
    HISTORY_ENTRY }o--|| PERSON : "谁连的"
```

| 实体 | 存在哪 | 主人 | 说明 |
|---|---|---|---|
| 设备 DEVICE、人 PERSON | tailscaled 的组网状态（不复制） | tailscaled | 人 = 组网账号，用 Tailscale 的用户编号（`UserProfile.ID`，数字）识别，显示名取 `DisplayName` |
| 一体远控安装 ONEDESK_INSTALL | 每台电脑的 `settings.json` 的 `install_id` | `config/` | 设备间握手时交换，用来把同一台电脑的多个节点合成一行（R-004） |
| 总是允许 ALWAYS_ALLOW | `trust.json` | `admission/` | 按人记；收回分享时清除（R-006 第 5 条） |
| 对端缓存 PEER_CACHE | `peers.json` | `peer/` | 每个装了一体远控的节点：安装编号、名字、系统、上次在线、最低版本；只补充组网状态里还存在的节点（节点从组网状态消失，比如收回分享，列表里就不再显示） |
| 已配对 iPhone PAIRED_PHONE | `trust.json` | `pairing/` | PIN 配对后视为本机主人的设备（R-019）；记证书指纹和配对时 WhoIs 得到的用户编号，连接时两样都要对上 |
| 会话 SESSION、请求 | 内存 | `admission/` | 同一时间最多一个会话；会话绑定（控制端推流证书指纹，控制端组网地址）；服务重启即结束 |
| 连接记录 HISTORY_ENTRY | `history.jsonl` | `history/` | 分享管理“最近谁连过” |

### 文件

| 文件 | 位置（Win / Mac） | 主人 | 内容 | 敏感级别 |
|---|---|---|---|---|
| `settings.json` | `C:\ProgramData\onedesk\` / `/Library/Application Support/onedesk/` | 组网服务 `config/` | 允许被控、兜底远程桌面、防睡眠、安装编号 | 普通 |
| `trust.json` | 同上 | 组网服务 `admission/`、`pairing/` | 总是允许名单、已配对 iPhone | 中：能决定谁免弹窗进来，只有 SYSTEM / root 能写（管理员本来就能提权，不另防） |
| `peers.json` | 同上 | 组网服务 `peer/` | 对端缓存 | 低 |
| `history.jsonl` | 同上 | 组网服务 `history/` | 每次连接一行：时间、谁、从哪台、时长、怎么进来的 | 中：家庭成员的使用记录 |
| `ui.json` | `%APPDATA%\onedesk\` / `~/Library/Application Support/onedesk/` | 主界面 | 画质默认值、窗口位置 | 普通 |
| 推流服务端证书和私钥 | Win DPAPI（机器范围）加密文件 / Mac System 钥匙串 | 组网服务 `pairing/`，启动推流进程后经 `hostctl.GetServerIdentity` 交给它（Mac 推流进程是用户身份，读不了 System 钥匙串） | 推流的 TLS 身份 | 高 |
| 推流客户端证书和私钥 | 主界面用户目录（moonlight 原有） | 主界面 | 本机作为控制端的推流身份 | 高：Win 用 DPAPI（用户范围），Mac 存登录钥匙串 |
| 组网状态 | `…/onedesk/tailscale/` | tailscaled | 组网节点密钥、登录状态 | 高：不出这个目录，不进日志 |

`trust.json` 和 `settings.json` 分开，是因为两者写的频率和敏感程度不同：设置是用户点开关，信任名单牵涉谁能免弹窗进来，权限更严、单独审计。`history.jsonl` 用追加写的行格式，保留最近 500 条、最多 180 天，启动时和每天一次截断（容量估算见下）。

字段级定义写在数据字典（本次已补 `settings.json` v1 新字段和 `trust.json`、`history.jsonl`、`peers.json`、`ui.json`）。`settings.json` 还没发布过，新字段直接并进版本 1，不写迁移；发布后再加字段才加版本号。

### 状态图（第 4 步状态机验证的输入）

被控端一次请求的准入状态（`admission/` 拥有）：

```mermaid
stateDiagram-v2
    [*] --> 空闲
    空闲 --> 询问中: 请求控制（非本人、未总是允许）
    空闲 --> 等提示条: 请求控制（本人 / 总是允许）
    空闲 --> 等提示条: 已配对 iPhone 开流（AuthorizeStream，无放行码）
    询问中 --> 询问中: 又来一个请求 → 排队 / 队首被拒、超时、取消而队列不空 → 下一个开始计时
    询问中 --> 等提示条: 电脑前的人点允许
    询问中 --> 空闲: 队首被拒 / 60 秒超时 / 取消，且队列空
    等提示条 --> 会话中: 收到合格的“提示条已显示”回报，或判定为例外
    等提示条 --> 询问中: 2 秒内没回报 → 这一个回 BANNER_FAILED；队列不空
    等提示条 --> 空闲: 2 秒内没回报 → 回 BANNER_FAILED；队列空
    会话中 --> 宽限: 推流断开（含调画质、切显示器重开流）
    宽限 --> 会话中: 60 秒内同一（证书指纹，组网地址）重新开流
    会话中 --> 空闲: 控制端 EndSession / 提示条点断开 / 收回分享 / 关「允许被控」/ 放行码 60 秒内没被用 / 例外结束后提示条没补出
    宽限 --> 空闲: 60 秒到 / 控制端 EndSession / 提示条点断开 / 收回分享
    note right of 会话中: 会话中、宽限中有人请求 → 立即回 BUSY，不排队
```

进入“会话中”之后队列里其余请求才全部结束、回“正在被 X 控制”（T-R006-7）；“等提示条”期间新来的请求排进队列（提示条失败时它们还有机会）。宽限期间提示条照常显示，后面加“（正在重连）”。“询问中”时本人也来请求：本人不用问，但当前有人在被问，按 R-006 第 4 条不抢占——本人的请求也排进队尾，轮到时直接放行（不弹窗）。这个细节交给第 4 步模型检查验证。

控制端一次会话的状态（`SessionModel` 展示，控制端组网服务拥有）：请求中 → 等对方允许 → 连接中 → 会话中 ⇄ 正在重连（≤ 60 秒）→ 已断开（带原因）。收到被控端的 `Ended`，或目标节点从本机组网状态里消失，立即“已断开：原因”，不进“正在重连”（T-R006-8、T-R012-2）。

### 容量估算

| 阶段 | 规模 | `trust.json` | `history.jsonl` | 对策 |
|---|---|---|---|---|
| 0→1 家人朋友 | 每人 ≤ 10 台电脑，分享给 ≤ 5 人 | < 5 KB | 500 行上限 ≈ 100 KB | 无 |
| 1→2 | 同上，加自动更新 | 同上 | 同上 | 无 |
| 2→3 自建控制服务器 | 设备和人可能上百 | 名单移到服务器 | 记录可上报 | 数据文件保留本机缓存角色，格式带 schema_version 可迁移 |

### 敏感数据分级

| 级别 | 数据 | 保护 |
|---|---|---|
| 高 | 推流证书私钥、组网节点密钥 | 系统密钥库（DPAPI / 钥匙串）或 tailscaled 自己的目录；永不进日志 |
| 中 | 总是允许名单、已配对 iPhone、连接记录、组网账号的邮箱 | 数据目录只有 SYSTEM / root 能写；日志里人只记用户编号 |
| 低 | 设置、画质偏好、窗口位置 | 普通文件 |
| 不落盘 | 剪贴板内容、画面、键鼠输入 | 只在内存里转发 |

## 接口（3d）

契约写在 `src/protocol/`（protobuf，规范 `docs/standards/api.md`）：

| 文件 | 两端 | 传输 |
|---|---|---|
| `src/protocol/peer.proto` | 组网服务 ↔ 其他电脑的组网服务 | 组网地址上的 TCP 47910，HTTP/2 明文（WireGuard 已加密）+ gRPC 帧；只绑定本机组网地址 |
| `src/protocol/ipc.proto` | 主界面（窗口和后台模式）↔ 组网服务 | Win 命名管道 `\\.\pipe\onedesk`，Mac Unix 套接字 `/var/run/onedesk.sock`，gRPC |
| `src/protocol/hostctl.proto` | 推流进程 ↔ 组网服务 | Win 命名管道 `\\.\pipe\onedesk-host`，Mac `/var/run/onedesk-host.sock`；只接受推流进程本身（Win 校验对端进程映像路径和签名，Mac 用对端 audit token 校验代码签名，不用 pid，防 pid 复用） |
| `src/protocol/errors.md` | 错误码表 | 每个错误码的中文提示、可否重试。一元调用失败时错误码放在 gRPC status 的 `ErrorInfo.reason`，流式调用放在消息里 |

`buf` 和 `protoc` 本机还没装：契约先手写，lint、breaking 检查和代码生成记入 `deferred`，第 5 步装好工具链时补。

### 关键流程

**发现与设备列表（R-004、R-008、R-013、R-017）**：组网服务从 tailscaled 拿到节点列表，对每个在线节点的 47910 端口发 `Hello`（3 秒超时，成功后每 30 秒一次 `GetStatus`）。回应了的才算“装了一体远控”，iPhone、没装的设备、官方客户端的节点都不会回应，自然不显示；同一个 `install_id` 的多个节点合成一行。离线的节点用 `peers.json` 里上次握手的结果显示“离线”，第二行“N 天前在线”；缓存只补充组网状态里还在的节点。分组：节点的用户编号等于本机的为“我的电脑”（本机那行另标 `is_self`）；节点是别人分享进本组网的（tailcfg 节点的分享标记，实验 E8 确认字段）为“分享给我的”；其余（例如我分享出去后、对方能被我看到的节点）不显示。版本：`Hello` 交换 `protocol_version`，大版本不同时，那台电脑的行显示“版本过旧，需升级到 ≥ x.y”：x.y 是两端里较新一方的大版本查表得到的一体远控版本（D-14，表在 `peer.proto` 注释；验收测试的假组网注入自己的表）。如果需要升级的是本机，检查器里写“本机需要升级”，并提示检查更新。直连 / 中继读 tailscaled 的对端状态；“重新检测”触发一次组网 ping（10 秒超时）后重读。离线超过 10 分钟：每台电脑自己从组网状态判断“我的电脑”里谁离线了，只在本人的电脑上弹通知（被分享人看不到主人的其他电脑，自然不会收到）。过期：读 tailscaled 给出的本机节点密钥过期时间，剩 ≤ 14 天时提示。

**请求控制和放行（R-005、R-006、R-012）**：

1. 控制端主界面调 `ipc.Connect`，带上**本次要用的推流客户端证书指纹**（证书在主界面所在用户的目录里，组网服务读不到，所以由主界面报；身份不靠它，靠 WhoIs）。控制端组网服务转成 `peer.RequestControl(请求编号, 证书指纹, 显示器)`。
2. 被控端用 TCP 对端地址问 tailscaled `WhoIs` 得到人和设备，按准入状态机处理。流里先发若干 `Waiting`；放行前通过 `ipc.WatchHost` 让后台模式显示提示条，收到合格的 `ipc.ReportBannerShown`（见安全设计「提示条」）才发 `Allowed(放行码, 推流地址端口)`；否则 `Refused{code}`。
3. **这条流在整个会话期间保持打开**，会话结束时被控端发最后一条 `Ended{code}`（`ENDED_BY_HOST` 提示条点断开、`SHARE_REVOKED`、`NOT_OPEN` 关了允许被控、`RECONNECT_TIMEOUT`）再关流。流断了（网络问题）不等于会话结束，控制端照常重连推流。
4. 控制端串流窗口连推流进程。补丁 `client-skip-pin` 把放行码放进 Moonlight 开流请求（`/launch`、`/resume`）的查询参数 `onedesk_grant`；补丁 `host-authorize-hook` 在处理开流请求时调 `hostctl.AuthorizeStream(证书指纹, 组网地址, 放行码)`。serverinfo、RTSP 等其余连接只核对“这个证书 + 这个地址有进行中的会话”。
5. 组网服务的规则：放行码第一次用时把会话绑定到（证书指纹，组网地址），放行码作废；会话存在期间（含 60 秒宽限），同一（指纹，地址）再开流一律放行、不用放行码——调画质、切显示器、断网重连都是“再开流”。放行码 60 秒内没被用，会话结束。会话只在状态图里列出的情况下结束；推流断开（`StreamEnded`，不论是否主动）只开始宽限。控制端主动断开走 `peer.EndSession`。

**同账号免 PIN（D-08，依赖实验 E5）**：Sunshine 原本要求客户端先用 PIN 配对。补丁 `host-authorize-hook` 把“这个证书配对过没有”的判断换成上面第 4、5 条；moonlight 侧补丁 `client-skip-pin` 让主界面跳过 PIN 流程，带放行码直接开流。E5 要证明这两处补丁能在不改推流加密的前提下生效；不行时的退路写在风险表。

**iPhone（R-019）**：官方 Moonlight 走原生 PIN 配对。推流进程调 `hostctl.PinRequested(配对编号, 客户端名, 组网地址)`；组网服务先对这个地址做 WhoIs，用户编号不是本机主人就直接拒绝、不提示输 PIN（防被分享人骗到本人级信任）。是本人才让后台模式提示“在本机设置里输入 PIN”，本机主人输入后 `ipc.SubmitPairingPin` → `HostCommand.submit_pin(配对编号, PIN)`，成功后证书指纹和用户编号记进 `trust.json` 的已配对 iPhone。iPhone 不会调 `RequestControl`：它开流时 `AuthorizeStream` 没有放行码，组网服务核对指纹和 WhoIs 用户编号都对上、且准入空闲，就走“等提示条”，提示条回报后才返回允许（这条路径最长 2 秒）。

**远程重启和兜底（R-009、R-010）**：`peer.RemoteRestart` 和 `peer.FallbackPlan` 只接受和被控端同一用户编号的请求，否则回 `PERMISSION_DENIED`（界面显示“无权操作”）。`FallbackPlan` 返回矩阵结果（能连 + 组网地址 + 用哪个程序 / 要装 Windows App + 链接 / 不支持 / 未开启），控制端按结果调起系统程序或内置 VNC 查看器。

**剪贴板和显示器（D-13）**：会话中两端主界面监听本机剪贴板的文本变化，经各自组网服务用 `peer.PushClipboard` 发给对端（只在会话中、只文本、≤ 1 MB，截断在 UTF-8 字符边界上）。接收方只认会话的另一端：被控端只收当前控制端（WhoIs 节点）的，控制端只收自己正在控制的那台的，其余回 `NOT_IN_SESSION`。被控端把内容只发给**当前控制台会话**里的后台模式写入剪贴板；控制端由发起这次会话的主界面写入。显示器：`peer.SwitchDisplay` → 被控端组网服务 → `hostctl` 让推流进程换采集的显示器（补丁 `host-switch-display`）。

**断网重连（R-018）**：串流窗口检测到画面中断就进入“正在重连”，最多 60 秒内反复重连推流。组网地址（100.x）不随 Wi-Fi、热点变化，所以（证书指纹，组网地址）不变，宽限期内或推流进程还没发现断线时重连都直接放行（第 5 条），不重新弹窗、不让别人插进来；超过 60 秒结束会话，控制端显示原因。

**收回分享（R-006 第 5 条）**：Tailscale 收回分享后，被分享人的节点从被控端的组网状态里消失（tailscaled 推送，通常 1～2 秒）。`admission/` 订阅组网状态变化：对应的人不再有节点可见 → 立即结束会话（`RequestControl` 流里发 `Ended{SHARE_REVOKED}`，再 `HostCommand.kick_client_cert_sha256` 断推流）。删“总是允许”更谨慎：只在本机组网处于 Running、网络图已完整收到时比对，“此人不可见”要间隔 5 秒连续两次确认才删，并写日志——防止服务刚启动、网络图还没到齐时误删（T-R014-1）。最长约 7 秒，满足 10 秒内生效。控制端那边目标节点同时从组网状态消失，按控制端规则直接“已断开”。

### 错误码

| 错误码 | 界面文字 | 可重试 |
|---|---|---|
| `BUSY` | 正在被 {显示名} 控制 | 稍后重试 |
| `DENIED` | 对方拒绝 | 立刻可以再请求 |
| `NO_ANSWER` | 无人响应 | 立刻可以再请求 |
| `NOT_OPEN` | 未开放控制 | 否（要到对方电脑上打开） |
| `MISSING_PERMISSION` | 那台电脑缺少系统权限 | 否 |
| `WAITING_LOGIN` | 等待本机登录 | 登录后可以 |
| `VERSION_TOO_OLD` | 版本过旧，需升级到 ≥ {版本} | 否 |
| `PERMISSION_DENIED` | 无权操作 | 否 |
| `BANNER_FAILED` | 被控端提示条没能显示，为安全起见没有连接 | 是 |
| `HOST_ABNORMAL` | 推流服务异常 | 远程重启后可以 |
| `RECONNECT_TIMEOUT` | 60 秒内没能重新连上 | 是 |
| `FALLBACK_OFF` | 那台电脑没开启兜底远程桌面 | 否 |
| `FALLBACK_UNSUPPORTED` | 不支持：系统没有远程桌面服务 | 否 |
| `PIN_WRONG` | PIN 不正确 | 是 |
| `ENDED_BY_HOST` | 对方断开了控制 | 是 |
| `SHARE_REVOKED` | 分享已收回 | 否 |

完整表（含内部错误码）在 `src/protocol/errors.md`。

## 安全设计（3e）

### 资产

| 资产 | 最怕什么 |
|---|---|
| 被控电脑的控制权（画面、键鼠） | 不该进来的人进来；电脑前的人不知道有人在控制 |
| 组网节点密钥、推流证书私钥 | 被偷走后冒充这台电脑或冒充控制端 |
| 总是允许名单、已配对 iPhone | 被篡改后有人免弹窗进来 |
| 剪贴板内容、画面 | 泄露（会议号、密码常在剪贴板里） |
| 连接记录 | 家庭成员隐私 |
| 系统账号密码（兜底远程桌面时输入） | 不经过我们，由系统远程桌面自己保护 |

### 攻击者画像

| 攻击者 | 能力 | 动机 |
|---|---|---|
| 被分享人（最需要防的一类） | 合法拿到一台电脑的分享，能连组网地址、能发协议消息 | 越权：看主人的其他电脑、远程重启、走兜底远程桌面、不经允许进来、改自报身份 |
| 同一局域网 / 公网上的陌生人 | 能扫这台电脑的局域网和公网地址 | 直接连推流端口、兜底远程桌面端口 |
| 本机的其他系统用户（家里共用电脑） | 能运行程序、读用户目录 | 改设置让自己远程进来；读别人的控制端证书；用这台电脑（主人的组网身份）免弹窗控制主人的其他电脑（单向门 U-10） |
| 正在控制本机的被分享人 | 在本机控制台会话里输入、运行程序 | 把本机当跳板控制主人的其他电脑；留一个假“后台模式”让以后进来没有提示条 |
| 拿到一台已登录电脑的人（电脑被偷） | 整台电脑 | 用它控制主人的其他电脑 |
| 恶意更新源 | 伪造新版本 | 装进后门 |

### 攻击面 × STRIDE

| 攻击面 | 威胁（STRIDE） | 防护 | 残余风险 | 验证 |
|---|---|---|---|---|
| 设备间协议 47910 | 冒充：消息里自报别人的身份 | 身份只认 tailscaled `WhoIs`（按 TCP 对端地址查），消息里没有身份字段 | 低 | 组件测试（伪造字段无效）；T-R006-9 |
| 设备间协议 47910 | 越权：被分享人调 `RemoteRestart`、`FallbackPlan` | 用户编号不同于被控端就拒绝 | 低 | T-R006-9 |
| 设备间协议 47910 | 拒绝服务：被分享人狂发请求 | **按人**（WhoIs 用户编号，不按节点）同时最多 1 个待处理请求、每分钟最多 6 次 `RequestControl`；消息大小上限 2 MB；超时 | 低 | 组件测试 |
| 设备间协议 47910 | 篡改 / 重放：重放“允许” | 放行码一次性、60 秒有效、绑定请求里报的证书指纹和 WhoIs 得到的组网地址；会话期间只认这一对（指纹，地址）；会改状态的请求带请求编号去重 | 低 | 组件测试 |
| 设备间协议 47910 | 篡改：往控制端剪贴板塞内容 | 控制端只收自己正在控制的那台发来的 `PushClipboard` | 低 | 组件测试 |
| 推流端口（Sunshine 47984～48010） | 冒充：陌生客户端直连 | 只绑定组网地址；防火墙只放行组网网段；每个连接 `AuthorizeStream` 核对放行码 + 证书指纹 + 地址 | 低 | T-R005-2、T-R005-4 实测端口扫描 |
| 推流端口 | 被分享人拿着旧放行码 / 自己的证书在会话外直连 | 放行码用过即废；会话结束后（指纹，地址）的绑定随之作废；任何人（含总是允许、本人）每次都要走 `RequestControl` 拿新放行码；只有已配对 iPhone 无放行码，但要指纹 + WhoIs 用户编号都对上 | 低 | 组件测试 |
| 推流端口 | 冒充：被分享人用官方 Moonlight 发起 PIN 配对，骗本机主人输 PIN | `PinRequested` 带组网地址，WhoIs 不是本机主人直接拒绝，不提示输 PIN | 低 | 组件测试 |
| 兜底远程桌面端口（3389 / 5900） | 越权：被分享人经组网连系统远程桌面 | 防火墙只放行**本人其他电脑**的组网地址（`guard/` 随组网状态更新规则）；还要系统密码。Win：开兜底时组网服务改注册表开启远程桌面，并**禁用系统自带的“远程桌面”入站规则组**（它默认对任何地址开放），只留自己的窄规则；Mac：用户在系统设置里打开屏幕共享（向导引导），pf 锚点只放行本人其他电脑的 5900。每 60 秒连同系统规则组一起校验 | 中：规则更新有几秒延迟；系统升级可能重置（校验会重建） | 实测 T-R010-6；组件测试 |
| 兜底远程桌面端口 | 公网 / 局域网直连 | 同上，只放行组网网段 | 低 | T-R005-2 |
| 被控提示条 | 信息不对称：控制者让提示条不显示 | 见下方「提示条判定规则」：先显示再推流；例外只由组网服务用系统 API 判定；只认控制台会话里签名合格的后台模式回报；提示条进程退出时立刻结束会话；提示条窗口排除在屏幕采集之外 | 中：Win 登录界面、锁屏、安全桌面例外（spec R-012 已接受） | T-R012-1～3、T-R012-4 实测 |
| 允许弹窗 | 欺骗：请求里伪造显示名 | 显示名取自 `WhoIs` 的组网账号显示名，不取请求内容 | 低：对方可以在 Tailscale 把自己的显示名改成别人 → 弹窗同时显示账号邮箱 | 评审 |
| 本机 IPC | 越权：本机其他系统用户改设置、看记录 | 管道 / 套接字只给交互式登录用户；危险操作（以 `ipc.proto` 标注为准：打开「允许被控」、打开兜底、输配对 PIN、退出组网登录、回答允许弹窗、打开总是允许、应用更新）要求**当前控制台会话的用户**；关闭类操作不算危险 | 中：家里共用电脑的成员彼此可改（接受） | 组件测试 |
| 本机 IPC | 越权：正在控制本机的被分享人把本机当跳板（单向门 U-10） | 本机正被非本人（`how` 不是 `own`、`phone`）控制时，含宽限：`Connect`、`RemoteRestart`、`FallbackPlan` 回 `IN_SESSION`，`WatchDevices` 只推本机一行，危险操作全部回 `IN_SESSION` | 中：他仍能在本机直接运行 mstsc 等程序连主人其他电脑的组网地址（兜底端口对本机开放），还要系统密码 → 风险登记 RK-09 | 组件测试 |
| 本机 IPC | 冒充：远程控制者经被控电脑的界面关提示条、改设置 | 后台模式的提示条和允许弹窗对远程输入无效：远程会话期间这两个窗口不接受来自推流输入的点击（只接受本机物理输入的检测做不到时，至少把“总是允许”和设置页的危险操作在会话中锁定） | 中：Win 上区分远程注入输入和本机输入不可靠 → 会话中设置页只读 | T-R012-1（关不掉）、组件测试 |
| 主界面后台模式 ↔ 推流进程 | 篡改：本机程序冒充推流进程调 `AuthorizeStream` | `hostctl` 通道校验对端进程映像路径和签名（Win）、audit token 和代码签名（Mac） | 低 | 组件测试 |
| 数据文件 `trust.json` | 篡改：普通用户写入自己免弹窗 | 数据目录只有 SYSTEM / root 能写（安装器设置 ACL） | 低 | 安装测试 |
| 证书私钥 | 泄露：被其他用户读走 | DPAPI / 钥匙串；不进日志 | 低 | 评审 + 日志检查脚本 |
| 剪贴板 | 泄露 | 只在会话中、只文本、不落盘不进日志；会话结束停止同步 | 低 | 日志检查脚本 |
| 连接记录、日志 | 泄露：日志里有邮箱、剪贴板 | 日志只记用户编号和设备名；`log_secrets.py` 扫描 | 低 | 工具 |
| 自动更新 | 篡改：伪造新版本、降级到旧的有漏洞版本、验签后换文件 | 只从发布页 HTTPS 下载；安装包必须用固定的发布证书签名（D-09）且哈希和清单一致；版本号必须大于当前版本；下载到只有 SYSTEM / root 能写的目录，用同一个文件句柄验签再执行 | 中：自签名证书本身没有吊销体系 → 证书指纹写死在程序里，换证书要出一个过渡版本 | 组件测试 |
| 电脑被偷 | 冒充：用偷来的已登录电脑控制主人的其他电脑 | 组网层：主人在 Tailscale 后台删掉那台设备，它立刻失去组网；文档写进“丢了电脑怎么办” | 中（依赖用户操作） | 评审 + 风险登记册 |

### 提示条判定规则（单向门 U-4 的细则）

1. **什么时候算例外**：只有组网服务用系统 API 判定控制台会话“没有登录用户 / 已锁定 / 处于安全桌面”时（Win：`WTSGetActiveConsoleSessionId` 加会话状态和输入桌面名；Mac：控制台用户为空或 loginwindow 在前台）。后台模式没在运行、没连上，**不算例外**，一律回 `BANNER_FAILED`。
2. **只认谁的回报**：`ReportBannerShown`、`WatchHost` 的提示条事件只接受当前控制台会话里、映像路径和签名校验通过的 onedesk 进程；快速切换用户后，后台会话里的后台模式回报无效。
3. **例外结束后要补出**：会话进行中控制台从例外回到普通桌面（解锁、离开安全桌面），后台模式已在运行，必须 1 秒内回报（R-012）；从登录界面首次登录时，组网服务一收到登录事件就把后台模式拉进新会话，限 3 秒回报（后台模式要先启动，1 秒做不到；已在核验台确认，D-16，R-012 补充说明已改）。超时没回报就结束会话，原因 `BANNER_FAILED`。

### 密钥与证书

| 密钥 | 谁生成 | 存哪 | 轮换 | 泄露了怎么办 |
|---|---|---|---|---|
| 组网节点密钥 | tailscaled 登录时生成 | tailscaled 状态目录 | 按 Tailscale 过期策略（默认 180 天，R-013 提醒） | Tailscale 后台删除该设备 |
| 推流服务端证书 | 组网服务首次运行生成 | DPAPI（机器）/ System 钥匙串，由组网服务持有，经 `hostctl.GetServerIdentity` 交给推流进程（内存） | 不定期；重装或手动“重置推流证书” | 重置；控制端下次开流自动接受新证书（身份已由组网和放行码保证） |
| 推流客户端证书 | 主界面首次运行生成（moonlight 原有），每个系统用户一张 | DPAPI（用户）/ 登录钥匙串 | 同上 | 重置；它只在带放行码的会话里有效，对端不长期记它 |
| 一次性放行码 | 被控端组网服务，每次放行 | 内存 | 每次一个，60 秒过期 | 不适用 |
| 发布签名证书（D-09） | 开发者本机生成一次 | 开发者电脑的密钥库，不进仓库、不进 CI 日志；CI 用加密机密变量 | 不轮换（Mac 授权绑定它）；泄露时出过渡版本换证书 | 见“自动更新”一行 |
| Tailscale API 密钥 | 不存在 | — | — | 设计上不需要（D-S2-6） |

### 安全基线（已在或补进验收标准）

- 推流、设备间协议、兜底远程桌面从局域网和公网连不上（T-R005-2 自动、T-R005-4 实测端口扫描）。
- 被分享人调远程重启、兜底远程桌面得到“无权操作”（T-R006-9）。
- 被控时提示条始终在、控制方关不掉、不出现在推流画面里（T-R012-1～3）。
- 开兜底前提示要有系统账号密码（T-R010-5）。
- 日志里没有剪贴板内容、私钥、邮箱（`tools/check/log_secrets.py`）。
- 提示条显示失败时不推流（第 5 步补组件测试，错误码 `BANNER_FAILED`）。

高残余风险进 `docs/system/risk-register.md`（见下节）。

## 备选方案

| 决定 | 选了 | 比较过的 | 为什么不选 |
|---|---|---|---|
| 推流授权放哪 | 推流进程每个连接问组网服务（`AuthorizeStream`） | ① 沿用 Sunshine 的“已配对客户端”名单，组网服务往里增删证书 | 两份授权数据（名单 + 准入状态）会不一致：会话结束忘了删、服务崩溃时残留，就留下免弹窗的后门。现在授权只有组网服务一个主人 |
| 设备间协议放哪 | 组网服务里的独立协议（Go，47910） | ② 扩展 Sunshine 自带的 HTTPS 接口（47990）③ 借用 Tailscale 的 Taildrop / 节点属性传消息 | ② 推流进程崩溃时协议也没了，而远程重启恰恰要在它崩溃时可用（R-009）；③ Taildrop 是文件传输，没有请求-回应语义，节点属性要改组网 ACL（要 API 密钥，违背 D-S2-6） |
| 认出“装了一体远控的节点” | 对每个在线节点发 `Hello` | ④ 用 Tailscale 标签（tag）标记 ⑤ 按主机名猜 | ④ 打标签要改 ACL、要管理员操作；⑤ 不可靠，iPhone 和同名电脑会误判 |
| 提示条谁来画 | 主界面后台模式（Qt，用户会话） | ⑥ 推流进程自己画 ⑦ 系统通知 | ⑥ Win 上推流进程在 SYSTEM 拉进用户会话时画窗口麻烦，Mac 推流进程是 LaunchAgent 也能画但我们改上游太多；⑦ 系统通知会自动消失，不满足“始终显示” |
| 提示条和推流的先后 | 先显示提示条再推流 | ⑧ 同时开始，提示条尽力而为 | ⑧ 后台模式没在运行（被关掉、崩溃）时，电脑前的人完全不知道被控，违背 R-012 |
| 本机 IPC | gRPC over 命名管道 / Unix 套接字 | ⑨ 沿用 tailscaled LocalAPI 风格的 HTTP + JSON | 规范定了 protobuf 契约（`api.md`），两端代码生成、版本检查一套工具；LocalAPI 本身照常在进程内用 |
| 兜底远程桌面的访问控制 | 组网服务维护防火墙规则，只放行本人其他电脑 | ⑩ 只放行组网网段 ⑪ 不限，靠系统密码 | ⑩⑪ 被分享人也在组网里，能直接连系统远程桌面，R-006 第 6 条只在界面上挡住不够 |
| 总是允许按什么记 | 按人（Tailscale 用户编号） | ⑫ 按设备 | spec 写的是“总是允许此人”；同一人换台电脑不用重新允许；收回分享按人清除 |

## 演进

| 单向门 | 到 2→3（自建控制服务器、iPhone 控制端）还成立吗 |
|---|---|
| 设备间协议（protobuf、47910、WhoIs 认人） | 成立：控制服务器可以作为另一个对端讲同一套协议；身份来源从 WhoIs 扩展为服务器签发，协议加字段不破坏 |
| 推流授权挂钩 | 成立：iPhone 控制端也走 `AuthorizeStream`，只是证书来源换成服务器配对 |
| 人 = Tailscale 用户编号 | 部分成立：自建服务器有自己的账号时，加一个“账号来源”字段迁移；`trust.json` 有 schema_version |
| 先显示提示条再推流 | 成立，与控制端是什么无关 |
| 本机数据文件 | 成立：名单可迁到服务器，本机保留缓存 |
| 兜底远程桌面防火墙规则 | 成立 |

## 横切关注点

- **隐私**：不收集任何数据，不联网上报；唯一的外网请求是组网（Tailscale）和检查更新。连接记录只在被控电脑本机。
- **性能**：设备间协议每台在线对端每 30 秒一次状态查询，消息 < 1 KB；10 台电脑时可忽略。`AuthorizeStream` 在本机，带放行码时耗时 < 5 毫秒；已配对 iPhone 那条路径要等提示条，最长 2 秒；都不影响出画面时间（R-005 ≤ 10 秒）。
- **日志与监控**：JSON 日志 10 MB 轮转（已有 `logx`）；记录准入决定（谁、何时、结果、原因）作为审计；关于页可导出日志给开发者排查。
- **埋点**：不做。spec 里的度量（登录成功率、直连占比、自动重启次数）只记在本机日志，用户自愿导出。
- **迁移**：`settings.json`、`trust.json`、`peers.json`、`ui.json` 带 schema_version（规范 08）；`history.jsonl` 每行带 `v` 字段。
- **部署形态**：Win 一个安装包（服务 + 推流 + 主界面 + wintun.dll），Mac 一个 .pkg（LaunchDaemon + LaunchAgent + App）；安装时检测官方 Tailscale 客户端并提示退出（D-11）。

## 风险与未决问题

| 风险 | 概率 | 影响 | 缓解措施 | 负责人 | 状态 |
|---|---|---|---|---|---|
| E5：Sunshine、moonlight 的授权补丁做不成免 PIN | 中 | 高（R-005 不输 PIN） | 退路：同账号电脑首次自动配对一次（组网服务替用户把 PIN 从一端传到另一端，用户无感），之后证书长期有效；授权挂钩保留 | Claude 实验，你确认结论 | 待实验（进第 5 步前） |
| E3：macOS 15 屏幕录制周期确认弹窗没人点时采集中断 | 中 | 中（Mac 无人值守） | 实测后在列表里显示“需要本机确认屏幕录制”；文档说明 | 需要你的 Mac | 待实验 |
| E7：wintun 预编译驱动许可与 GPL 分发 | 低 | 中 | 发布前复核许可条款；不行就用户首次运行时从官方下载 | Claude 复核 | 待复核 |
| Win 上区分远程注入输入和本机物理输入不可靠 | 高 | 中（控制者可能点掉允许弹窗里的东西） | 会话中设置页只读、允许弹窗只在空闲时出现（会话中来的请求直接回“正在被 X 控制”）、提示条“断开”只能结束会话不会扩大权限 | Claude 实现 | 已有缓解 |
| 兜底远程桌面的防火墙规则被系统升级或用户重置 | 中 | 中 | 组网服务启动时和每 60 秒校验一次规则，不一致就重建并写日志 | Claude 实现 | 已有缓解 |
| 电脑被偷后被用来控制主人的其他电脑 | 低 | 高 | 文档写“丢了电脑先去 Tailscale 后台删设备”；2→3 再考虑远程吊销 | 你确认 | 接受 |
| 自签名发布证书泄露 | 低 | 高 | 私钥只在开发者电脑和 CI 加密变量；泄露时出过渡版本 | 你保管 | 接受 |
| 被控电脑 = 主人的组网身份：控制它的人（被分享人、共用电脑的其他系统用户）能以主人身份到达主人的其他电脑 | 中 | 高 | 被非本人控制时界面里的连接、远程重启、兜底一律回 `IN_SESSION`；兜底端口还要系统密码；残余：在本机直接运行 mstsc 等程序 | 你确认（单向门 U-10） | 部分缓解 |
| E8：Tailscale 分享后，被控端能否看到被分享人的节点、WhoIs 能否得到他的用户；“分享给我的”用哪个节点字段判断 | 中 | 高（收回分享检测、分组都靠它） | 实验确认后定字段；不行就改成按控制端请求时登记 | Claude 实验 | 待实验（进第 5 步前） |
| E9：macOS 授予屏幕录制后推流进程是否要重启才能采集 | 中 | 低 | 要重启就由组网服务在检测到授权变化后自动重启推流进程（R-003“不用手动重启”） | Claude 实验 | 待实验 |

## 实验证据

- E1、E2、E4、E6 已完成（ADR 0001「实验」）：组网用系统网卡、Mac 声音用系统采集、分享走后台页面、三个组件本机编通。
- E3、E5、E7、E8、E9 未做，进第 4、5 步前做（`.devflow/state.json` 的 `deferred`），结论回写本文件和 ADR。E5 现在还要证明：放行码能放进 `/launch`、`/resume` 的查询参数，且 Sunshine 一次会话里的多个连接都能按（指纹，地址）放行。

## 评审记录

第 3 步无上下文设计评审，结果写在下面。

2026-12-08，`devflow:fresh-reviewer` 子代理只看文件评审（design.md、spec.md、三个 proto、errors.md、数据字典、术语表、规范、锁定的验收测试、原型）。严重 6 条、一般 13 条、建议 9 条、未证实 3 条，全部处理如下。

| 问题 | 严重程度 | 处理 |
|---|---|---|
| S1 放行码怎么带、"一次性"指什么没定义；调画质、重连会被拒 | 严重 | 已改：放行码放 `/launch`、`/resume` 查询参数；会话绑定（指纹，地址），会话和宽限期内再开流不用放行码；推流断开只开始宽限（「请求控制和放行」第 4、5 条，状态图加“宽限”） |
| S2 控制端证书指纹来源三处矛盾 | 严重 | 已改：指纹由主界面在 `ipc.Connect` 里报，经 `peer.ControlRequest` 带过去；Hello 里的指纹字段删掉 |
| S3 被分享人把被控电脑当跳板控制主人其他电脑 | 严重 | 已改：被非本人控制时 IPC 的连接、远程重启、兜底回 `IN_SESSION`，列表只推本机（核验台确认，D-17）；新增单向门 U-10、风险 RK-09 |
| S4 提示条例外判定缺失、回报不校验来源 | 严重 | 已改：新增「提示条判定规则」三条；首次登录 3 秒已在核验台确认（D-16） |
| S5 iPhone PIN 配对没绑组网身份；iPhone 绕开准入 | 严重 | 已改：`PinRequested` 带组网地址先 WhoIs，非本人直接拒；已配对 iPhone 记用户编号；配对编号防串用；状态图加 iPhone 开流路径 |
| S6 被控端结束会话时控制端收不到通知 | 严重 | 已改：`RequestControl` 流贯穿整个会话，结束时发 `Ended{code}`；目标从组网状态消失也直接“已断开”；新增 `ENDED_BY_HOST`、`SHARE_REVOKED` |
| G1 状态机缺转换 | 一般 | 已改状态图：队列不空回“询问中”、放行码 60 秒未用结束、等提示条期间排队、进会话后才清队列、宽限期提示条文字 |
| G2 启动时误删总是允许 | 一般 | 已改：网络图完整后、间隔 5 秒两次确认才删 |
| G3 对端缓存只在内存 | 一般 | 已改：持久化为 `peers.json`，登记数据字典；缓存只补充组网状态里还在的节点 |
| G4 Mac 推流私钥和进程权限冲突 | 一般 | 已改：服务端证书由组网服务持有，经新增的 `hostctl.GetServerIdentity` 下发 |
| G5 连接记录 `how` 取值不一致 | 一般 | 已统一为 `own / always / asked / phone`，只记建立了的会话 |
| G6 危险操作清单不一致 | 一般 | 以 `ipc.proto` 为准回写安全表和 U-7 |
| G7 错误码承载不完整、`busy` 拼不出显示名 | 一般 | 已改：一元调用错误码放 gRPC `ErrorInfo.reason`；`ipc.Device` 加 `controlled_by` |
| G8 版本对照表和 T-R017-1；旧版本一侧显示 | 一般 | 已写：取较新一方的大版本查表，验收测试假组网注入自己的表；本机要升级时检查器写明 |
| G9 剪贴板大小、来源、会话引用、发给谁 | 一般 | 已改：消息上限 2 MB、按 UTF-8 边界截断；只收会话另一端；`ipc.ClipboardText` 带请求编号；只发给控制台会话的后台模式 |
| G10 更新防降级、验签后换文件 | 一般 | 已改：版本必须更高；SYSTEM 专用目录、同一句柄验签执行 |
| G11 Windows 自带“远程桌面”规则组 | 一般 | 已改：开兜底时禁用系统规则组，只留窄规则，60 秒校验时一起查 |
| G12 任务依赖不对、曳光弹不带提示条 | 一般 | 已改任务清单：提示条最薄版本并进 K-01，调整测试归属和依赖 |
| G13 单向门遗漏 | 一般 | 已加 U-10（被控电脑 = 主人组网身份）、U-11（进程权限划分），U-7 代价补全 |
| 建议 1～9 | 建议 | 已改：`Device.group` 只留 mine / shared 另加 `is_self`；`KickClient` 改成实际字段；手机指纹只留 `paired_phones`；总是允许来源改 R-006 第 3 条；trust.json 写权限统一；`RequestWaitCard.outcome` 对齐错误码；Mac 用 audit token；`Display` 加 `name`；限流按人 |
| 未证实 3 条 | — | 列为实验 E8（分享后节点可见性和分组字段）、E9（Mac 授权后要不要重启推流）；多个 PIN 并发由配对编号解决，E5 时顺带确认 |

## 单向门清单（请你一次看完，逐条批注“同意 / 改成…”）

| 编号 | 决定 | 选了什么 | 放弃了什么 | 代价 | 到 2→3 还成立吗 |
|---|---|---|---|---|---|
| U-1 | 设备间协议 | protobuf + gRPC，组网地址上的 TCP 47910，只绑组网地址；身份只认组网 WhoIs；版本 `major.minor` 从 1.0 起 | 扩展 Sunshine 的 HTTPS 接口；借 Taildrop | 端口号、消息格式发布后只能加不能改 | 成立 |
| U-2 | 推流授权 | 给 Sunshine 打补丁，开流时问组网服务（一次性放行码 + 证书指纹 + 地址，会话期间认这一对指纹和地址）；不用它自己的配对名单 | 由组网服务往 Sunshine 名单里增删证书 | 多一个上游补丁要跟版本；依赖实验 E5 | 成立 |
| U-3 | 人的身份 | Tailscale 用户编号（显示名只用于显示） | 按设备、按邮箱 | 换 Tailscale 账号等于换了个人 | 部分成立，留了迁移缝 |
| U-4 | 提示条 | 先显示再推流；后台模式没回报就拒绝连接；例外只限组网服务判定的登录界面、锁屏、安全桌面（细则见「提示条判定规则」） | 尽力而为 | 主界面后台模式必须常驻；它崩溃时会话会断 | 成立 |
| U-5 | 兜底远程桌面访问 | 组网服务维护防火墙规则，只放行本人其他电脑 | 只放行组网网段；不限 | 要改系统防火墙（Win 防火墙规则、Mac pf） | 成立 |
| U-6 | 本机数据文件 | `settings.json`、`trust.json`、`history.jsonl`（500 条 / 180 天）、`peers.json`、`ui.json`，见数据字典 | 一个大文件；SQLite | 多个文件各自迁移 | 成立 |
| U-7 | 本机 IPC 的权限 | 本机任何交互式登录用户能用；危险操作（以 `ipc.proto` 标注为准：开允许被控、开兜底、输 PIN、退出登录、回答允许弹窗、开总是允许、应用更新）要求是控制台会话的用户；会话中危险操作回 `IN_SESSION` | 只有管理员能改 | 家里共用电脑的成员互相能改设置；而且任何能登录这台电脑的人都能以主人身份免弹窗控制主人的其他电脑（见 U-10） | 成立 |
| U-8 | 自动更新 | 从发布页 HTTPS 下载，校验固定发布证书签名和哈希，指纹写死在程序里 | 不校验；买正式证书 | 换证书要出过渡版本 | 成立 |
| U-9 | 剪贴板 | 只在会话中、只文本、≤ 1 MB、不落盘不进日志，两个方向都同步，只收会话另一端的 | 只单向；带图片 | 复制大段文字会被截断（提示） | 成立 |
| U-10 | 被控电脑 = 主人的组网身份 | 沿用 D-05：一台电脑登录的是主人的组网账号，谁能操作这台电脑，谁就在组网上“是”主人；我们只在一体远控自己的界面里挡（被非本人控制时不能连其他电脑、远程重启、兜底） | 每台电脑单独的设备身份 + 自建授权（要服务器） | 残余：被分享人或共用电脑的成员可以在本机运行别的程序连主人其他电脑的组网地址（兜底端口还要系统密码）；分享电脑前要知道这一点 | 2→3 有自建控制服务器后可以改成设备级身份 |
| U-11 | 进程的权限划分 | 组网服务 SYSTEM / root；Win 推流进程以 SYSTEM 跑在用户会话，Mac 推流进程是用户 LaunchAgent；推流服务端私钥只在组网服务手里 | 全部跑在用户身份；推流进程自己存私钥 | 安装器布局、升级路径都按这个定，改了要动已装用户 | 成立 |

## 任务清单

纵向薄切片，每片从组网服务到界面打通一件用户能做成的事。K-01 是曳光弹。

```mermaid
flowchart LR
    K01["K-01 曳光弹（含最薄提示条）"]:::start --> K03["K-03 允许被控与权限"]:::step
    K03 --> K02["K-02 列表全貌"]:::step
    K02 --> K04["K-04 会话功能"]:::step
    K03 --> K05["K-05 提示条细则"]:::step
    K01 --> K07["K-07 守护与远程重启"]:::step
    K07 --> K08["K-08 兜底远程桌面"]:::step
    K05 --> K06["K-06 分享与允许"]:::step
    K08 --> K06
    K04 --> K09["K-09 重连"]:::step
    K06 --> K10["K-10 提醒"]:::step
    K05 --> K11["K-11 iPhone"]:::step
    K06 --> K12["K-12 安装包、关于、更新"]:::gate
    K11 --> K12
```

| 编号 | 切片（用户能做成什么） | 涉及的层 | 对应需求 | 要变绿的测试 | 依赖 | 状态 |
|---|---|---|---|---|---|---|
| K-01 | 曳光弹：两台同账号的 Win 电脑，一台在列表里看到另一台并点连接出画面（不输 PIN），被控端先显示最薄的提示条（后台模式 + `ReportBannerShown`），从第一片起就不存在没有提示条的推流路径 | 组网服务 net/peer/admission/ipc、推流授权挂钩、主界面设备页和串流窗口、后台模式 | R-002、R-004、R-005、R-012 | T-R002-1、T-R005-1 | E5 | 未开始 |
| K-02 | 列表全貌：分组、过滤、合并多节点、对端缓存、直连 / 中继和重新检测、离线、版本过旧 | peer、net、DevicesModel、检查器 | R-004、R-008、R-017 | T-R004-1～3、T-R008-1～2、T-R017-1～2 | K-03（T-R004-2 要关允许被控） | 未开始 |
| K-03 | 首次向导、允许被控和权限引导（Mac 屏幕录制、辅助功能，Win 防火墙），开机自启、防睡眠、Mac 等待登录 | config、guard、HostModel、WizardModel | R-003、R-011、R-016 | T-R003-1～3、T-R011-2～3、T-R016-1 | K-01 | 未开始 |
| K-04 | 会话功能：默认 1080p60 主显示器、调画质、切显示器（再开流走会话绑定）、剪贴板（后台模式写入） | peer、推流补丁、StreamToolbar、后台模式 | R-007 | T-R007-1～3 | K-02 | 未开始 |
| K-05 | 提示条细则：断开（`Ended` 通知控制端）、不进画面、例外判定、回报来源校验、例外结束补出；Win 登录界面可连 | 后台模式、admission | R-012、R-011 | T-R012-1～3、T-R011-1 | K-03 | 未开始 |
| K-06 | 分享与允许：分享页、允许弹窗、排队、总是允许、收回、记录、跳板限制 | admission、history、ShareModel、AllowPrompt | R-006 | T-R006-1～9 | K-05、K-08（T-R006-9 要远程重启和兜底） | 未开始 |
| K-07 | 守护与远程重启 | daemon、peer | R-009 | T-R009-1～6 | K-01 | 未开始 |
| K-08 | 兜底远程桌面矩阵和防火墙规则（含系统自带规则组） | guard、peer、FallbackDialog、内置 VNC 查看器 | R-010 | T-R010-1～5、T-R005-2 | K-07 | 未开始 |
| K-09 | 断网自动重连 | 串流窗口、admission 宽限期 | R-018 | T-R018-1～3 | K-04 | 未开始 |
| K-10 | 掉线和过期提醒 | net、后台模式通知 | R-013 | T-R013-1～2 | K-06（T-R013-2 用到分享） | 未开始 |
| K-11 | iPhone 用 PIN 配对（WhoIs 校验、配对编号、无放行码开流路径） | pairing、hostctl、PairingPinBox | R-019 | T-R019-1～2 | K-05 | 未开始 |
| K-12 | 安装包、关于页、自动更新（防降级、同句柄验签） | 构建脚本、update、HostModel | R-001、R-014、R-015 | T-R001-1～2、T-R014-1、T-R015-1 | K-06、K-08、K-11（T-R014-1 要总是允许、兜底、iPhone） | 未开始 |
