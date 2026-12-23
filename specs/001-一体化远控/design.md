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
| `peer/` | 设备间协议的服务端和客户端；握手、版本兼容；发现哪些节点装了一体远控（代码在 `node/peer.go`） | 对端缓存 `peers.json`：每个节点的握手结果、上次在线时间（重启后列表仍能显示离线的电脑；读写在 `peercache/`） |
| `admission/` | 准入状态机：谁能控制、排队、60 秒超时、单会话、收回分享后清理 | 当前会话、请求队列（内存） |
| `trust/` | `trust.json` 的读写（一把按路径的锁、写临时文件再改名，K-06）；“总是允许”名单（`trust/always.go`，状态机的 `SetAlwaysAllow` 动作由 node 交给它写） | `trust.json` 的“总是允许”名单 |
| `daemon/` | 拉起、监控、重启推流进程（R-009）：`policy.go` 重启决策，`supervisor.go` 执行（拉起函数由各平台给，`cmd/onedesk-svc/host_*.go`） | 失败计数（内存，服务重启后清零） |
| `pairing/` | iPhone 输 PIN 配对；推流服务端证书和私钥 | `trust.json` 的已配对 iPhone（经 `trust/` 读写，和总是允许名单互不覆盖）；推流服务端身份（DPAPI 机器范围 / System 钥匙串） |
| `ipc/` | 给主界面和推流进程用的本机接口（K-01 先写在 `node/ipc.go`、`node/hostctl.go`，模块多了再拆出来） | 无 |
| `node/` | 把各模块接成一台电脑上的组网服务：执行准入动作、设备间协议服务端和客户端、发现其他电脑、拼设备列表 | 无（只接线） |
| `config/` | 读写设置文件（已有 `store.go`） | `settings.json` |
| `guard/` | 防火墙规则（推流、设备间协议、兜底远程桌面只放行组网地址）、防睡眠、远程时暂停 Mac 的隔空投送接口（`awdl.go`，R-045） | 无（规则由设置和组网状态推出，启动时重建）；Mac 上有一个“接口是我们关的”标记文件 |
| `history/` | 连接记录：只记连上了的会话，最多 500 条、180 天，启动时和每天裁一次（K-06） | `history.jsonl` |
| `update/` | 检查新版本、下载、校验签名、调用安装器 | 无 |

主界面只拥有界面自己的偏好（画质默认值）和推流客户端证书（每个系统用户一张，在用户目录里）；K-04 实现时这两样都存在 moonlight 自己的设置文件 `onedesk.ini` 里，原设计的 `ui.json` 没有用（见「K-04 设计补充」第 2 条，待你确认）。推流进程不拥有任何授权数据：它的“已配对客户端”名单不再使用（证书挂钩见 3d）。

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
    W["MainWindow（替换 moonlight 的 main.qml）"]:::start --> SH["Shell"]:::step
    SH --> SB["Sidebar（导航 + 本机卡片 MeCard）"]:::step
    SH --> DP["DevicesPage"]:::step
    SH --> SP["SharePage（K-06）"]:::step
    SH --> HP["HostSettingsPage"]:::step
    W --> WZ["WizardPage"]:::step
    W --> SW["StreamWindow（moonlight SDL 窗口 + StreamToolbar）"]:::step
    DP --> DL["DeviceList → DeviceRow"]:::step
    DP --> IN["DeviceInspector → DeviceHero、ConnectionPath、LinkStats、DeviceNotes、InspectorActions"]:::step
    BG["后台模式 Agent"]:::start --> CB["ControlBanner"]:::step
    BG --> AP["AllowPrompt"]:::step
    BG --> NT["NoticeStack → NoticeCard（通知卡片）"]:::step
```

### 基础组件（`src/ui/base/`，设计系统已有样子）

`OdButton`（主 / 普通 / 文字 / 危险 / 危险实心，`loading`；`checked`：一组里正在用的那个，文字前打勾，R-044）、`OdStatus`（状态胶囊）、`OdSwitch`、`OdSegmented`、`OdListGroup` + `OdListRow`（系统设置式分组列表）、`OdTextField`（含 `error` 晃动）、`OdPinField`、`OdCheckbox`、`OdDialog`（顶部滑下的确认框）、`OdMenu`、`OdToast`、`OdSkeleton`、`OdEmptyState`、`OdCallout`（蓝 / 橙 / 红 / 绿提示块）、`OdCountdownBar`。**新增**：分享管理的“最近谁连过”表格 `OdTable`，3b 起补进样式页（设计系统里原写“3a 原型时补”，原型已画出样子）；码率滑块 `OdSlider`（K-04，用 Qt Quick Controls 的 Slider 拿键盘和读屏，外观只用令牌）；线条图标 `OdIcon`（K-13，原型的 SVG 图标换算成路径放 `base/icons.js`，用 Shape 画，换色不糊）。K-06 实际做了 `OdCheckbox`、`OdTable`（只读、按比例分列、长字省略），并把本机设置页的内联组件提成 `OdGroupCard`（原型 `.grp-card`）、`OdSectionTitle`（`.sect > h3`）；倒计时条在 `AllowPrompt` 里直接画，没单独做 `OdCountdownBar`。

### 业务组件（属性、状态、数据来源、事件）

| 组件 | 目录 | 关键属性（类型，必填） | 自有状态 | 数据来源 | 事件 |
|---|---|---|---|---|---|
| `MainWindow` | `src/ui/` | 无（`initialView`、`windowMaterial` 由 `onedeskui.cpp` 给） | 无 | — | 无。替换 moonlight 的 `main.qml`（补丁 ui-home）：标题“一体远控”、系统标题栏、Windows 11 上 Mica 材质（`decorateMainWindow`），没有材质时不透明底；提供 moonlight 串流页引用的 `window`、`stackView`、`toolBar`、`streamSegueErrorDialog`，K-13 |
| `Shell` | `src/ui/` | 无 | 当前页 `view`（devices / shares / settings） | `WizardModel`、`HostModel` | 无。侧栏 + 内容两栏，窗口窄于 980 侧栏收成 64；没登录时推向导；放 `SessionLayer`，K-13 |
| `Sidebar`、`NavItem`、`MeCard` | `shell/` | `current`、`compact`、`selfName`、`address`、`host: HostModel` | 选中滑块位置 | `DevicesModel.selfName`、`WizardModel.address`、`HostModel` | `navigated(view)`。本机卡片：名字、“本机 100.x，可被控”、「允许被控」开关、缺权限时“去本机设置授权”，K-13。2026-12-11 改版：`NavItem` 是彩色图标块 + 名字（`tile`、`order` 由在 Column 里的位置给），选中项是浮起白卡加蓝色指示条；底部 `SidebarToggle`（`collapsed`、`toggled()`）一键收起 / 张开，`Sidebar` 加 `canToggle`、`toggleRequested()`，收起状态由 `Shell` 记在本机 |
| `DeviceList` | `devices/` | `model: DevicesModel`、`currentId` | 无 | `DevicesModel` | `selected(id)`。两层 ListView：底层画分组卡片和滑动的蓝色选中底，上层画行（ListView 的高亮总在行下面，同一层会被卡片白底盖住），K-13 |
| `DeviceRow` | `devices/` | `name`、`subtitle`（系统，加谁分享的、几天前在线）、`formFactor`、`statusText`、`statusKind`、`online`、`isSelf`、`selected`、`first` | 悬停时图标放大；离线变淡 | `DevicesModel` 的一行 | `selectRequested()`。行上没有连接按钮（原型如此：先在检查器看清状态再连；K-13 前的实现放了按钮，和原型不符） |
| `DeviceGroupHeader` | `devices/` | `section: string`（mine / shared） | 无 | `ListView.section` | 无 |
| `DeviceInspector` | `devices/` | `device: var`（`DevicesModel.device(id)` 给的一台，必填）、`acting`（正在做的那一件事：`recheck` / `restart` / `fallback`，对应按钮转圈）、`connecting`、`note`（上一件事的结果）、`quality`（画质默认值） | 换设备时的淡入上浮 | `DevicesModel.device()`（随 `revision` 重读）；`acting`、`note` 来自 `DevicesModel.actingWhat` 和 `actionFinished` | `connectRequested()`、`recheckRequested()`（K-02）；`restartRequested()`（K-07）；`fallbackRequested()`（K-08）；`settingsRequested()`（本机，K-13）；`renameRequested(name)`（R-027）；`requestControlRequested()` 随 K-06 加 |
| `DeviceHero` | `devices/` | `formFactor`、`glow`（按状态的光）、`tiltX`、`tiltY` | 无（倾斜动画） | `Device.form_factor` | 无。渲染图形状在 `devices/art.js`（原型 `hero()` 换算），K-13 |
| `DeviceName` | `devices/` | `name`、`canRename`（本机或“我的电脑”里在线的）、`busy` | 点铅笔或双击名字换成输入框，回车保存、Esc 或点别处取消 | `DevicesModel.device()` 的 `name`、`group`、`isSelf`、`online` | `renameRequested(name)` → `DevicesModel.rename`（`ipc.RenameDevice`），结果走 `actionFinished`（R-027） |
| `InspectorActions`、`DeviceNotes` | `devices/` | `device`、`acting`、`connecting` / `whyShown` | “查看原因”展开、“···”菜单 | `DevicesModel.device()` | 同 `DeviceInspector`。按原型 `.cta`：本机“打开本机设置”；推流服务异常“远程重启服务 + 兜底远程桌面”；其他“连接 / 请求控制”，中继加“查看原因”，“···”里是重新检测、远程重启服务、用兜底远程桌面连接，K-13 |
| `ConnectionPath` | `devices/` | `kind: enum{direct, relay, none}`、`relayName: string`、`idleText: string`（没有连接时写在线上，如“离线”） | 无（动画） | `DeviceItem.link` | 无 |
| `LinkStats` | `devices/` | `latencyMs: int`、`fps: int`、`mbps: int`、`samples: list<int>` | 数字递增、曲线描出 | 延迟和曲线来自 `Link.latency_samples`（组网服务每 5 秒 ping）；帧每秒、兆比特每秒是画质默认值（连上后按它开流；串流中的实测值等真机时看 moonlight 的统计再定，K-09 没接：R-018 只管重连） | 无。K-13 |
| `RequestWaitCard` | `devices/` | `owner: string`、`secondsLeft: int`、`queuePosition: int`、`outcome: string`（`waiting` 或 `src/protocol/errors.md` 里 RequestControl 会返回的错误码） | 无 | `SessionModel.pending` | `cancelRequested()` |
| `ProxyTunNotice` | `devices/` | `adapter: string`（`WizardModel.proxyTun`） | `copied`；QtCore Settings `devices/settledAdapter`（点过不再提示的网卡名） | `ClipboardWatch.copy` | 无。设备页列表顶上的橙底提醒：本机开着代理软件虚拟网卡，「复制绕开设置」「已设置好，不再提示」，R-030 |
| `FileDropPad` | `host/` | `agent: AgentModel` | `enabledNow`（每次会话开始重读 onedesk.ini 的 `host/dropSendPad`）、拖进来时高亮 | `FileSender`（C++，`src/app/agent/`） | 无。被控端屏幕右侧的发送浮窗：拖文件进来逐个发给控制端，显示进度、已发送、错误，R-031；进推流画面（`objectName: fileDropPad`，onedeskui.cpp 不排除它），控制者也能点「下载」，2026-12-11 |
| `FileToast` | `session/` | 无 | `show(name, folderUrl)`，8 秒后自己收起 | 无 | 无。控制端串流时右下角“收到 文件名”+「打开文件夹」，R-031；文件由 `FileReceiver`（C++，`src/app/session/`）写进「下载」 |
| `ToolbarPanels` | `session/` | `want: string`（要展开哪个；`panel` 是正在显示的，收起动画播完才变空）、`quality`、`liveBitrateKbps: int`（R-045）、`displays`、`currentDisplay`、`scaleBusy: bool`（R-044）、`shelf: FileShelf` | 无 | `QualityPanel`、`DisplayMenu`、`FileShelfPanel` | `qualityApplied`、`displayPicked`、`scalePicked(step)`（R-044）、`closeRequested`。串流工具条下方展开的面板，三选一（从 `StreamToolbar` 拆出，R-035）。Esc 用快捷键收：等对方改缩放时按钮都不可用，没有控件拿着键盘焦点 |
| `WindowMorph` | `session/` | 无 | 动画中的窗框位置 | `SessionLayer`（`SessionModel.windowActionRequested`、`streamWindowRect()`、`minimized`） | 方法 `play(from, to)`。串流窗口切全屏 / 窗口 / 最小化时的过渡：透明、不接收输入的置顶小窗里半透明窗框从旧位置变到新位置并淡出，系统关了动画时不播 |
| `FileShelfPanel` | `session/` | `shelf: FileShelf` | `nothingToPaste`；拖进来时高亮 | `ShelfRow`、`ShelfReceived`、`FileShelf`（C++，`src/app/session/`） | `closeRequested()`。串流工具条「文件传输」面板：标题下写文件去哪里下载；拖文件、Ctrl+V 或「粘贴」放上，列出、可移除，每行写对方下载到哪一步；点到别处不收（要从资源管理器拖），拖着文件经过收起的工具条会自动展开，R-035 |
| `ShelfReceived` | `session/` | `peerFiles`（`FileShelf.peerFiles`）、`files`（`FileShelf.received`） | `fetch(id)` | `ShelfPeerRow` | 无。文件传输面板下半截“从对方拿文件”：被控端上复制的文件（点「下载」走 `ipc.FetchFile`）和被控端直接发来的文件，R-035 反方向 |
| `ShelfPeerRow` | `session/` | `modelData`：名字、大小、`state`（ready / downloading / saved）、进度、所在文件夹 | `fetch()` | `OdButton` | 下载中按钮禁用；存好了按钮换成「打开文件夹」，R-035 |
| `SharedFileList` | `host/` | `offers: AgentModel.offers`、`fetcher: FileFetcher` | 无 | `OdButton` | 无。被控端发送浮窗下半截“对方放上来的文件”：每个「下载」、进度、“已存进「下载」”和「打开文件夹」；发送浮窗开关关着时有文件也出来，R-035 |
| `AssistSettings` | `host/` | `invites` | QtCore Settings `host/dropSendPad`（默认开） | `SettingRow` | 无。本机设置「远程协助」一节：剪贴板识别（R-029）、被控时拖拽文件显示发送浮窗（R-031） |
| `LoginWaiting` | `wizard/` | `account: WizardModel` | `now`（每秒刷新倒计时）、复制后“已复制”2 秒 | `OdButton` | 无。向导第 1 步等浏览器授权时的卡片：三步说明、还剩几分几秒、再打开 / 复制登录链接 / 取消；WizardModel 加 `loginUrl`、`loginDeadline`、`cancelLogin`、`copyLink`，R-032 |
| ~~`FallbackDialog`~~ | — | K-08 没做成对话框：矩阵结果只有一句话，写在检查器的 `note` 里；能连时 `DevicesModel.fallbackConnect` 直接调起系统程序（Win `mstsc /v:地址`、Mac `vnc://地址`），要装 Windows App 时同时打开下载页。做内置 VNC 查看器（D-12）时再看要不要窗口 | — | — | — |
| `StreamToolbar` | `session/` | `deviceName`、`linkKind`（direct / relay）、`latencyMs`、`displays: list`（只有一块、也不能改显示缩放时不显示菜单）、`currentDisplay: int`、`scaleBusy: bool`（正在等对方改完缩放，R-044）、`quality: Quality`、`liveBitrateKbps: int`（现在的码率，0 = 被控端不能边推边改，R-045）、`reconnecting`（K-09：状态写“正在重连”，橙） | 展开着的面板（画质 / 显示器） | `SessionModel` | `qualityRequested(w, h, fps, kbps)`、`displaySwitchRequested(int)`、`displayScaleRequested(index, step)`（R-044，点了以后面板不收，要看着新的一档打勾）、`disconnectRequested()`；方法 `showNotice(text)`（交给 `ToolbarNotice`）；`direct`（R-036 公网直连会话，不显示「文件传输」、不接拖放）。单独的无边框置顶小窗（不画进 SDL 串流窗口：那里没有 Qt 控件和读屏），K-04。2026-12-11：条身拆成 `StreamBar`、显示器菜单拆成 `DisplayMenu`；加 `windowed`、`windowToggleRequested()`、`minimizeRequested()`；平时收起只露把手（`reveal` 动画），面板打开时拿激活、失去激活收回。2026-12-22：收起后状态圆点停住（`StreamBar.revealed`、`OdStatus.still`），不然这个置顶小窗整个会话都按屏幕刷新率重画 |
| `QualityPanel` | `session/` | `quality: Quality`、`nativeRes`（那台电脑当前显示器的“宽x高”，列在分辨率第一项）、`liveBitrateKbps: int`（R-045） | 面板里正在选的分辨率、帧率、码率 | `StreamToolbar` | `applied(w, h, fps, kbps)`（点“按新画质重新连接”）。滑块选的是最高码率；`liveBitrateKbps` 大于 0 时下面写现在的码率、底部写“会自动降低”，等于 0 时底部仍教人调低。分辨率里总有这次连接正在用的那一项：会话中对方改了缩放或换了显示器，它就不再等于那台电脑的屏幕 |
| `DisplayMenu` | `session/` | `displays: list`（每块带 `scaleSteps`）、`currentDisplay: int`、`scaleBusy: bool` | 无 | `ToolbarPanels` | `picked(index)`、`scalePicked(step)`。显示器面板：每块显示器一个按钮，正在推的那块高亮；下面是正在推的那块的「显示缩放」（`ScalePicker`），少于两档时不显示，R-044 |
| `ScalePicker` | `session/` | `steps: list`（一项是 `{ text, percent, looksLikeWidth, looksLikeHeight, isCurrent, isRecommended }`，从小到大）、`busy: bool` | 无 | `DisplayMenu`（`SessionModel.displays` 里那块屏幕的 `scaleSteps`） | `picked(step)`。各档全摊开，不用下拉框：工具条是刚好包住内容的小窗，浮层会被切掉；下拉框按上下键还会当场换项。打勾的永远是对方报来的现值，点了不先换勾，R-044 |
| `ToolbarNotice` | `session/` | 只读 `showing: bool`（这时工具条不收） | 显示 3 秒的计时 | 无 | 方法 `show(text)`，上一句还在就直接换掉。工具条下方的一句话：切到了哪块显示器、缩放改成了多少或为什么没改成、剪贴板只同步了前 1 MB（从 `StreamToolbar` 拆出，R-007、R-044） |
| `StreamLoading` | `session/` | `stage`（moonlight 原文阶段名）、`running` | 无 | `SessionModel.deviceName` | 无。画面出来前的等待页（moonlight `StreamSegue` 载入它）：本机和那台电脑之间的经线、流动光点、准备 / 协商 / 接通三段进度，接通变绿；2026-12-11 用户要求不沿用 moonlight 的转圈 |
| `SessionLayer` | `session/` | `stack`（设备页所在的页面栈） | 无 | `SessionModel` | 无。放行后把 moonlight 的 `StreamSegue` 推上页面栈、串流中显示 `StreamToolbar`、开发时显示 `FakeStreamWindow`；从 `DevicesPage` 拆出（页面 200 行上限），K-04 |
| `QualityDefaults` | `session/` | 无 | 无 | `SessionModel.defaultQuality` | 无（直接调 `setDefaultQuality`，改了立即存盘）。本机设置「画质默认值（控制别的电脑时）」，K-04；码率写明是最高值、会自动降（R-045） |
| `ReconnectOverlay` | `session/` | `reconnecting`、`secondsDown`、`ended`、`deviceName`、`reason` | 进场淡入、转圈 | `SessionModel.reconnecting`、`secondsDown`、`dropped`、`message` | `giveUpRequested()`（“不等了，断开”）、`dismissRequested()`（“回到设备列表”）。原型 `netDrop` 的 `.over`：盖住整个主窗口的弹出层（重开流时 moonlight 的“正在连接”页推在页面栈里，被它盖住、不闪），K-09 |
| `FakeStreamWindow` | `session/`（开发用） | `deviceName`、`displayName`、`quality` | 无 | `SessionModel` | `closeRequested()`。假组网里没有推流进程，`ONEDESK_IPC` + `ONEDESK_FAKE_STREAM=1` 时代替串流窗口，验工具条，K-04 |
| `ReconnectOverlay` | `session/` | `secondsDown: int`、`ended: bool`、`reason: string` | 无 | `SessionModel` | `giveUpRequested()` |
| `SharePage` | `pages/` | `selfName` | 无 | `ShareModel`（自己建，页面显示时 `active`，每 5 秒重读） | 无。三节：“分享这台电脑”（打开分享页）、“已分享给”（`ShareRow`，空时 `ShareEmpty`）、“最近谁连过”（`OdTable`），K-06。R-029 改版：加 `address`、`host`、`inviteOpened()`；顶上换成 `ThisDeviceCard` + `InviteSteps` |
| `DirectCard` | `share/` | `shares: ShareModel` | 开着且有连接码时显示码和 PIN；开不起来时红字写原因 | `SharePage` | 无。「公网直连」卡：开关（`ShareModel.setDirect`）、连接码和 PIN 各带「复制」、「换一个」PIN、经公网直连总是允许的人（「取消」），R-036 |
| `DirectConnectDialog` | `devices/` | 无 | 无 | `DevicesPage` | `connectRequested(code, pin)`。设备页「用连接码连接」小窗：填连接码和 PIN，之后进度在设备页底部等待卡，R-036 |
| `ThisDeviceCard` | `share/` | `name`、`address`、`host: HostModel` | 无 | `SharePage` | `inviteRequested()`。“本设备”标题 + 「允许别人控制」开关（HostModel.allowControl）、本机名字大字、组网地址、「邀请别人控制」按钮，R-029 |
| `InviteSteps` | `share/` | 无 | 三张卡等高（`tallest`） | 无 | 无。邀请别人的三步，R-029 |
| `InviteWatcher` | `share/` | `enabledPref`（「远程协助剪贴板识别」，QtCore Settings `share/clipboardInvite`，默认开） | `found`（认到的邀请） | `ClipboardWatch`（C++，`src/app/share/`）、`invite.js` | 方法 `markOwnShare()`。剪贴板变了或窗口回前台时用 `invite.js` 判断，处理过的码记在 `share/handledInvite`，点邀请的时间记在 `share/ownShareAt`，R-029 |
| `InviteBanner` | `share/` | `mode`（"" / incoming / own） | 滑入动画、own 时 6 秒后自己收 | `InviteWatcher` | `acceptRequested()`（浏览器打开链接）、`dismissed()`，R-029 |
| `ShareRow` | `share/` | `name`、`initial`、`tint`、`always` | “收回分享”下面展开的确认 | `ShareModel.shares` 的一项 | `alwaysToggled(on)`、`revokeRequested()`（打开 Tailscale 后台分享页）。原写的 `ShareList`、`HistoryTable` 合进了页面和 `OdTable`，K-06 |
| `PermissionList` | `host/` | `items: list<Permission>`（名字、已授权、说明） | 无 | `HostModel.permissions` | `grantRequested(name)` |
| `AllowControlCard` | `host/` | `host: HostModel` | 无 | `HostModel` | 无（直接调 `setAllowControl`、`grant`）；首次向导第 2 步用，K-03 实现时加 |
| `PairingPinBox` | `host/` | `host`（HostModel：`paired`、`pinAskName`、`pinBusy`、`pinMessage`、`pinOk`） | 输入内容、出错提示（框标红）、取消配对的确认 | `HostModel` | 直接调 `submitPin(pin)`、`unpair(id)`、`clearPinMessage()`（K-11 实现时改：和本机设置其他行一样直接用 HostModel，不再往外抛信号） |
| `ControlBanner` | `host/`（后台模式） | `who: string`（控制者显示名）、`fromDevice: string`、`reconnecting: bool` | 计时；等第一帧画完 | `AgentModel` | `shown()`（画好后）、`disconnectRequested()`；方法 `redrawAndReport()`（再画一帧后发 `shown`）。拒绝一切关窗请求；窗口排除出屏幕采集（`src/app/host/captureguard`，K-05） |
| `AllowPrompt` | `host/`（后台模式） | `agent: AgentModel`（`askWho`、`askLogin`、`askFrom`、`askSeconds`、`queued`、`nextWho`） | “总是允许此人”勾选（换人清掉）、本地倒计时 | `AgentModel`（`HostEvent.ask_queue`） | 无；直接调 `agent.answer(allow, always)`。独立顶层窗口，屏幕顶上居中，拒绝关窗（K-06） |
| `NoticeStack` | `host/`（后台模式） | 无；方法 `add(kind, title, text, link)` | 卡片列表（最多 3 张，12 秒后各自消失） | `AgentModel.noticeArrived` | 无；独立的顶层窗口，屏幕右上角，不抢焦点、不进推流画面（K-10） |
| `NoticeCard` | `host/`（后台模式） | `title`、`text`、`linkText`（为空不显示按钮） | 无 | `NoticeStack` | `linkActivated()`（打开网址）、`dismissed()`（点 ×）；样子照原型 `.ntf` |
| `VncWindow` | `vnc/`（只在 Win 版） | `deviceName`、`address`（组网地址，开发时可带端口） | 账号、密码输入（不保存，连上即清空） | `VncSession` | 无（关窗即断开）；`DevicesModel.vncRequested` 时由 `DevicesPage` 建，K-08b |
| `WizardSteps` | `wizard/` | `step: int`、`account: WizardModel`、`host: HostModel`；第 2 步的允许被控卡片由页面放进默认属性（业务组件不跨模块引用，K-03 实现时定） | 无 | `WizardModel`、`HostModel` | 无（2026-12-10 起只管标题、说明和每步操作；登录、再打开浏览器直接调 `WizardModel`） |
| `WizardActions` | `wizard/` | `step`、`account`、`host`（“继续”能不能点看它们） | 无 | `WizardModel`、`HostModel` | `next()`、`back()`、`skipAllowControl()`。2026-12-10 从 `WizardSteps` 拆出：有上一步时上一步靠左、继续靠右，欢迎和完成时主按钮加宽居中 |
| `WizardHero` | `wizard/` | `step`、`flowing`（连线上有数据点在走）、`linked`（连通变绿） | 动画相位 | 无 | 无。每步上方的主图：欢迎光环、三台电脑连成网、完成对勾；`reducedMotion` 时静态 |
| `WizardRail` | `wizard/` | `step`、`names` | 无 | 无 | 无。向导左栏：选中底色滑到当前步、做完的步之间竖线变绿 |

### 视图模型（`src/app/<模块>/`，C++，只经 `src/app/ipc/` 调组网服务）

`DevicesModel`（订阅 `WatchDevices`）、`SessionModel`（控制端的请求和会话）、`ShareModel`（分享名单、总是允许、记录）、`HostModel`（本机设置、权限、配对、组网账号、关于、更新）、`WizardModel`、`AgentModel`（后台模式：订阅 `WatchHost`，驱动提示条和允许弹窗）。只在 Win 版：`VncSession`（内置 VNC 查看器的一次连接，`src/app/vnc/`，不经组网服务，直接连对方组网地址的 5900）和画面控件 `VncView`（K-08b）。

R-036 公网直连（`docs/adr/0002-公网直连.md`）在视图模型上的改动：`ShareModel` 加 `direct`、`directPeople`、`setDirect(on)`、`newDirectPin()`、`copy(text)`（ipc.SetDirect，GetShares.direct）；`SessionModel` 加 `connectDirect(code, pin)` 和 `direct`（直连会话工具条不显示「文件传输」），放行时用 `Grant.host_name` 当对方名字；`AgentModel` 加 `askDirect`（允许弹窗提醒名字是对方自报的）。主界面错误码文字表 `src/app/ipc/ipcclient.cpp` 由检查 `tools/check/error_texts.py` 保证和 errors.md 一致。

R-044、R-045 的改动：`SessionModel` 加 `setDisplayScale(index, step)`、`scaleBusy`（等对方改完）、`liveBitrateKbps`（现在的码率，0 = 没在串流或对方不能边推边改），`displays` 每块带 `scaleSteps`，会话中整份换、单独发 `displaysChanged`；`HostModel` 加 `pauseAirdrop`、`setPauseAirdrop(on)`。`RateLink`（`src/app/session/`，在自己的线程里）把收包情况喂给规则 `RateControl`、把算出的码率发给被控端、每 10 秒写一行日志；它不经组网服务，直接用 moonlight 的控制流。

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
| `settings.json` | `C:\ProgramData\onedesk\` / `/Library/Application Support/onedesk/` | 组网服务 `config/` | 允许被控、兜底远程桌面、防睡眠、远程时暂停隔空投送（R-045）、安装编号 | 普通 |
| `trust.json` | 同上 | 组网服务 `admission/`、`pairing/` | 总是允许名单、已配对 iPhone | 中：能决定谁免弹窗进来，只有 SYSTEM / root 能写（管理员本来就能提权，不另防） |
| `peers.json` | 同上 | 组网服务 `peer/` | 对端缓存 | 低 |
| `history.jsonl` | 同上 | 组网服务 `history/` | 每次连接一行：时间、谁、从哪台、时长、怎么进来的 | 中：家庭成员的使用记录 |
| `ui.json` | `%APPDATA%\onedesk\` / `~/Library/Application Support/onedesk/` | 主界面 | 画质默认值、窗口位置 | 普通 |
| `display-scale.json` | Win 安装目录的 `config\`（和 `sunshine.conf` 一起）/ Mac 没有 | 推流进程 `src/host/` | 远程改过、还没改回去的显示缩放（R-044） | 低 |
| `meridiandesk.ini` 的 `meridiandesk/rate/` 一组 | `%APPDATA%\meridiandesk\` / `~/.config/meridiandesk/` | 主界面 `src/app/session/` | 控制过的每台电脑上次稳在多少码率（R-045） | 普通 |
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
    询问中 --> 空闲: 队首被拒 / 60 秒超时 / 取消 / 收回分享，且队列空；关「允许被控」（队列全回 NOT_OPEN）
    等提示条 --> 会话中: 收到合格的“提示条已显示”回报，或判定为例外
    等提示条 --> 询问中: 这一个结束且队列不空、队首要问（见下一行的几种结束）
    等提示条 --> 等提示条: 这一个结束且队首是本人 / 总是允许的人
    等提示条 --> 空闲: 这一个结束且队列空：2 秒内没回报 / 后台模式退出（BANNER_FAILED）、回报前点了提示条上的断开（DENIED）、取消、收回分享、关「允许被控」
    会话中 --> 宽限: 推流断开（含调画质、切显示器重开流）
    宽限 --> 会话中: 60 秒内同一（证书指纹，组网地址）重新开流
    会话中 --> 收尾中: 控制端 EndSession / 提示条点断开 / 收回分享 / 关「允许被控」/ 放行码 60 秒内没被用（GRANT_INVALID）/ 后台模式退出或例外结束后提示条没补出（BANNER_FAILED）
    宽限 --> 收尾中: 60 秒到 / 控制端 EndSession / 提示条点断开 / 收回分享 / 关「允许被控」/ 后台模式退出
    收尾中 --> 空闲: 推流进程回报已踢掉（Kicked）或 5 秒没回报、重启了推流进程，收起提示条；队列空
    收尾中 --> 询问中: 同上，队列不空、队首要问
    收尾中 --> 等提示条: 同上，队首是本人 / 总是允许的人
    note right of 会话中: 会话中、宽限中、收尾中有人请求 → 立即回 BUSY，不排队
```

“收尾中”是第 4 步模型检查加的（F1）：会话结束时组网服务先发 `kick`，等推流进程回 `hostctl.Kicked`（画面真的停了）才收起提示条、处理下一个请求；5 秒没回就重启推流进程。组网服务进程崩溃或重启时，推流进程发现 `Commands` 流断了就立刻断开所有客户端（F2）。

进入“会话中”之后队列里其余请求才全部结束、回“正在被 X 控制”（T-R006-7）；“等提示条”期间新来的请求排进队列（提示条失败时它们还有机会）。宽限期间提示条照常显示，后面加“（正在重连）”：组网服务对同一 `request_id` 再发一次 `show_banner`，带 `reconnecting`。“询问中”时本人也来请求：本人不用问，但当前有人在被问，按 R-006 第 4 条不抢占——本人的请求也排进队尾，轮到时直接放行（不弹窗）。第 4 步模型检查覆盖了这种情况，没有发现问题。

控制端一次会话的状态（`SessionModel` 展示，控制端组网服务拥有）：请求中 → 等对方允许 → 连接中 → 会话中 ⇄ 正在重连（≤ 60 秒）→ 已断开（带原因）。收到被控端的 `Ended`，或目标节点从本机组网状态里消失，立即“已断开：原因”，不进“正在重连”（T-R006-8、T-R012-2）。

### 状态机验证（第 4 步）

**做法**：本机没有 TLA+，用 Python 写了同样性质的显式状态穷举检查（`verification/admission_model.py`，一条命令重跑 `python specs/001-一体化远控/verification/run_all.py`，项目内 skill `admission-model-check`）。模型的每一步对应设计里一个不可分割的操作：组网服务的准入是单一写入者（一个协程串行处理事件），所以“组网服务处理一个事件”是一步；它和后台模式、推流进程、控制端之间的消息都按先进先出、可以任意延迟送达建模。

**先拆共享**：会被并发写的只有准入状态（当前会话、排队、放行码、总是允许）。它只归 `admission/` 一个协程写，其他模块发事件给它，不直接改，所以拆完只剩“消息到达顺序”这一种并发，模型专门查它。

**规模**：两个请求者（被分享人 X 要问、本人 O 不用问），每人最多请求 2 次；每次运行最多出 1 次故障，九种故障各跑一遍：断网、后台模式退出（提示条消失）、收回分享、关「允许被控」、组网服务崩溃重启、消息重复送达（请求、提示条回报、踢人指令各一种，查幂等），以及 K-05 加的锁屏（再解锁，后台模式还在）、注销到登录界面（再登录，后台模式随登录重新起来），以及 K-06 加的“主人在分享管理页拨一次某人的总是允许”（打开时他正在问就等于允许）。电脑前的人允许 / 拒绝 / 不理、各种 60 秒和 2 秒计时器、补出时限到点都是随时可能发生的事件。为了跑得完，每条消息通道最多同时积 2 条未处理消息（只限制新发起的事件，处理消息的步骤不受限，不会造成假卡死）。九种合计约 4690 万个状态（K-06 的 toggle 一项 212 万），并行约 10 分钟、内存二十几 GB（结果存在 `verification/last-run.md`）。

**要守住的规则**（编号沿用需求，没有为了通过而放宽）：

| 规则 | 大白话 | 被打破的后果 |
|---|---|---|
| R-006 第 4 条 | 同一时间最多一路画面在推 | 两个人同时看到、操作这台电脑 |
| U-4、R-012 | 谁的画面在推，屏幕上就有写着谁的提示条；例外只有：提示条刚消失、组网服务已经下令踢掉他、指令还在路上；控制台在锁屏 / 登录界面（R-012 补充说明已接受）；刚回到普通桌面、还在补出时限里（D-16 的 1 秒 / 3 秒） | 电脑前的人不知道正在被谁看 |
| R-006 第 2、3 条 | 被分享人在推流，一定是电脑前的人允许过或勾过总是允许 | 没经同意被控制 |
| R-006 第 5 条 | 收回分享后（消息都送达了），被分享人不在推流、不是当前会话、不在排队 | 收回了还能看 |
| R-003 | 关了「允许被控」后（消息都送达了），没有会话、没有画面 | 关了还能被连 |
| R-006 第 4 条 | 只在确实有会话时才回“正在被 X 控制” | 没人控制却说忙，连不上 |
| U-4 | 消息都送达后，屏幕上的提示条一定是当前会话那个人的 | 提示条写错人或残留 |
| 一致性 | 消息都送达后，控制端以为在推流，推流进程里就真有这路画面 | 控制端卡在假的“会话中” |
| 活性 | 从任何状态都能回到空闲、所有控制端都有结果 | 某个请求永远在等 |

**查出的问题和改法**（按原设计跑出的最短出错路径，业务话）：

| 编号 | 出错路径 | 打破的规则 | 改法（已改进状态图和协议） |
|---|---|---|---|
| F1 | bob 在控制 → 电脑前的人点断开 → 本人马上请求 → 后台模式先收起 bob 的提示条、显示本人的 → 本人通过，而推流进程还没执行“踢掉 bob” | 同一时间两路画面；bob 的画面在推却没有他的提示条 | 加“收尾中”：会话结束先发 `kick`，推流进程断开后回 `hostctl.Kicked`，组网服务这时才收起提示条、处理下一个；收尾中有人请求回“正在被 X 控制”；5 秒没回就重启推流进程 |
| F2 | 本人在控制 → 组网服务崩溃重启 → 新的组网服务不知道有会话，后台模式和它的连接断了，收起提示条 → 推流进程还在推 | 画面在推却没有提示条，也没人会去踢 | 推流进程发现 `hostctl.Commands` 流断了，立刻断开全部客户端，重新订阅上之前拒绝新开流 |
| F4 | 本人请求 → 后台模式显示提示条后退出（提示条消失，组网服务回“提示条失败”）→ 本人再请求 → 上一次的“已显示”回报这时才到 → 被当成这一次已显示，放行 | 画面在推，屏幕上没有提示条 | 提示条和回报本来就带 `request_id`，写明组网服务只认当前这次请求的回报（`ipc.proto` 的 `ReportBannerShown` 注释） |
| F5（K-05） | 本人请求 → 被控电脑注销到登录界面（后台模式随之退出，判定为例外，不等提示条就放行）→ 本人开流 → 有人登录回到普通桌面 → 新起的后台模式不知道有会话 | 画面在推，屏幕上没有提示条，而且一直没有 | 回到普通桌面时组网服务重发提示条（`Banner.show_seq` 加一），解锁限 1 秒、刚登录限 3 秒等带着这个编号的回报，没等到就结束（`BANNER_FAILED`）；只认这次编号，锁屏前那次显示的迟到回报不算 |

第 5 步开工前的一致性检查又补了两处，模型和 `src/svc/admission/` 同步改过：
- 提示条已弹出、回报还没到时电脑前的人点了“断开”：这次请求按拒绝（`DENIED`）处理，迟到的回报不能再放行；
- 已经回过拒绝或结束的请求编号记 2 分钟（`timing.RequestIDMemory`），重复送达不再排队、不再弹窗。模型只检查了“还在等”的请求重复送达，这一条靠单元测试守。

另外检查了“收起过期提示条”（F3：迟到回报到达时让后台模式收起那次提示条）是否需要：关掉它，各种故障下规则都守住。原因是给后台模式的消息先进先出，组网服务结束一次请求时总是先发“收起”再发下一次的“显示”，所以没有加这条规则。

**故意改坏**：把“允许后等提示条回报才放行”改成“允许后马上放行”，检查立刻报错，最短路径 3 步（本人请求 → 收到允许 → 开流，屏幕上没有提示条）。每个修复单独关掉，也都能报出对应的问题，`run_all.py` 每次都核对这几项，防止检查空转。

**模型没覆盖的**（靠测试和真机验证）：三个以上请求者、每人 3 次以上请求；一次运行里两次故障；消息通道积压超过 2 条；计时器的具体时长（模型只看先后，不看秒数，1 秒 / 3 秒补出提示条由 `admission/exception_test.go` 验）；锁屏和登录界面互相切换（模型只走“进一次例外、回一次桌面”）；iPhone 不经 `RequestControl` 直接开流的路径（和本人走同一个“等提示条”，没单独建模）；状态指纹用 64 位哈希，几千万状态下撞车的概率在十万分之一量级以下。

**在真代码上重放**（K-05）：并发测试 T-C4-1～3（`tests/acceptance/test_concurrency.py`）在真的组网服务上按 F1、F2、F4 的出错路径走，驱动让推流进程的“已踢掉”、后台模式的提示条回报迟到；T-C4-1 的后来者先用本人的另一台电脑（分享在 K-06 接，规则不看来人是谁）。在 `admission/machine.go` 上把“等已踢掉再放下一个”、“只认当前请求的回报”分别改坏，对应的 T-C4 都变红。F2 的推流进程一侧（指令流断了 1 秒内断开全部客户端）在真的推流进程代码上量（`src/host/test/smoke.py`）。T-C4-4 就是 `run_all.py`。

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

lint 规则在 `src/protocol/buf.yaml`（标准规则加注释必填；设计里共用 `Result`、`Empty` 这类请求 / 回复消息，相关几条命名规则豁免，理由写在文件里）。组网服务的 Go 代码由 `buf generate` 生成到 `src/svc/protocol/`；`tools/proto.py` 检查 lint、格式、生成代码是否最新，有发布标签后再做 `buf breaking`（接进 `tools/test.py` 和 CI）。C++ 两端（推流进程、主界面）的生成第 5 步写它们的 IPC 客户端时加。

### 关键流程

**发现与设备列表（R-004、R-008、R-013、R-017）**：组网服务从 tailscaled 拿到节点列表，对每个在线节点的 47910 端口发 `Hello`（3 秒超时），成功后订阅对方的 `WatchStatus`：订阅时先推一条，之后对方状态一变就推（关允许被控、被占用、推流异常、等待登录要马上反映到列表，T-R004-2、T-R009-2/5/6、T-R011-2）。回应了的才算“装了一体远控”，iPhone、没装的设备、官方客户端的节点都不会回应，自然不显示；同一个 `install_id` 的多个节点合成一行（在线的优先，都离线时取上次在线晚的；本机自己的旧节点并进本机那一行）。一遍发现里的握手并行、都结束（含拿到对方第一条状态）才推列表（`Node.Discover`），列表第一次出现一台电脑时开放与否就是对的。离线的节点（以及在线但一体远控没回应的，比如组网服务正在重启）用 `peers.json` 里上次握手的结果显示“离线”，第二行“N 天前在线”，FileVault 记的是对方最近一次推来的状态；缓存只补充组网状态里还在的节点。分组：节点的用户编号等于本机的为“我的电脑”（本机那行另标 `is_self`）；节点是别人分享进本组网的为“分享给我的”（tailscaled 对端状态里用户不是本人、且不是 `ShareeNode`；`ShareeNode` 是反方向——我把本机分享给别人后，对方的节点为了能连进来也出现在我的网络图里，这些不显示；字段在实验 E8 用两个账号确认）。版本：`Hello` 交换 `protocol_version`，大版本不同时，那台电脑的行显示“版本过旧，需升级到 ≥ x.y”：x.y 由较新的一方查自己的表得到（D-14，表在 `peer.proto` 注释；验收测试的假组网注入自己的表）：较新的是发起方时自己就知道，较新的是应答方时放在 `HelloReply.min_app_version` 里告诉较旧的一方；较旧的一方不查表。如果需要升级的是本机，检查器里写“本机需要升级”，并提示检查更新。直连 / 中继读 tailscaled 的对端状态（`CurAddr` 不为空即直连，`Relay` 是中继区域）；“重新检测”（`ipc.Recheck`）对那台电脑每个在线节点发一次 disco ping（10 秒超时），2 分钟内以检测结果为准（tailscaled 的旧直连路径要过一阵才作废），之后回到对端状态。中继时检查器列出原因和处理步骤（`src/protocol/errors.md`「检查器说明」）。版本不兼容的电脑不订阅状态，`ipc.Connect` 对它直接回 `VERSION_TOO_OLD`。离线超过 10 分钟：每台电脑自己从组网状态判断“我的电脑”里谁离线了，只在本人的电脑上弹通知（被分享人看不到主人的其他电脑，自然不会收到）。过期：读 tailscaled 给出的本机节点密钥过期时间，剩 ≤ 14 天时提示。

**请求控制和放行（R-005、R-006、R-012）**：

0. 控制端已经有一个本机发起、还没结束的到这台电脑的会话时，再点连接不发新请求：控制端组网服务在 `ipc.Connect` 流里直接回那次会话的 `grant`（同一 `request_id`），主界面把已有串流窗口提到前面（T-R014-1 连续两次连接同一台电脑）。被控端的规则不变：会话中别人的新请求仍回 BUSY。
1. 控制端主界面调 `ipc.Connect`，带上**本次要用的推流客户端证书指纹**（证书在主界面所在用户的目录里，组网服务读不到，所以由主界面报；身份不靠它，靠 WhoIs）。控制端组网服务转成 `peer.RequestControl(请求编号, 证书指纹, 显示器)`。
2. 被控端用 TCP 对端地址问 tailscaled `WhoIs` 得到人和设备，按准入状态机处理。流里先发若干 `Waiting`；放行前通过 `ipc.WatchHost` 让后台模式显示提示条，收到合格的 `ipc.ReportBannerShown`（见安全设计「提示条」）才发 `Allowed(放行码, 推流地址端口)`；否则 `Refused{code}`。
3. **这条流在整个会话期间保持打开**，会话结束时被控端发最后一条 `Ended{code}`（`ENDED_BY_HOST` 提示条点断开、`SHARE_REVOKED`、`NOT_OPEN` 关了允许被控、`RECONNECT_TIMEOUT`、`GRANT_INVALID` 放行码 60 秒没用、`BANNER_FAILED` 后台模式退出或提示条没补出；控制端自己结束时为空）再关流。流断了（网络问题）不等于会话结束，控制端照常重连推流。
4. 控制端串流窗口连推流进程。`Allowed` 里除了放行码，还带**被控端的推流服务端证书**：控制端没做过 PIN 配对，手里没有可钉的证书（实验 E5 发现）。补丁 `client-skip-pin` 钉住这张证书，把放行码放进 Moonlight 开流请求（`/launch`、`/resume`）的查询参数 `onedesk_grant`，主界面直接用组网服务给的地址和证书建会话，不走 moonlight 自己的 mDNS 发现和已存电脑列表。补丁 `host-authorize-hook` 在 TLS 校验时（不带放行码）和处理开流请求时（带放行码）各调一次 `hostctl.AuthorizeStream`。TLS 校验时的规则：有进行中的会话、或有发给这一对（指纹，地址）的未用放行码、或是已配对的 iPhone（指纹在已配对 iPhone 里、WhoIs 是本机主人），就放行 serverinfo、applist 这类非开流请求；TLS 校验从不触发“等提示条”（Moonlight 会定时拉 serverinfo，否则每次都弹）；RTSP 和音视频流用开流时下发的密钥，不再单独校验证书。
5. 组网服务的规则：放行码第一次用时把会话绑定到（证书指纹，组网地址），放行码作废；会话存在期间（含 60 秒宽限），同一（指纹，地址）再开流一律放行、不用放行码——调画质、切显示器、断网重连都是“再开流”。放行码 60 秒内没被用，会话结束。会话只在状态图里列出的情况下结束；推流断开（`StreamEnded`，不论是否主动）只开始宽限。控制端主动断开走 `peer.EndSession`。

**同账号免 PIN（D-08，依赖实验 E5）**：Sunshine 原本要求客户端先用 PIN 配对。补丁 `host-authorize-hook` 把“这个证书配对过没有”的判断换成上面第 4、5 条；moonlight 侧补丁 `client-skip-pin` 让主界面跳过 PIN 流程，带放行码直接开流。E5 要证明这两处补丁能在不改推流加密的前提下生效；不行时的退路写在风险表。

**iPhone（R-019）**：官方 Moonlight 走原生 PIN 配对。推流进程调 `hostctl.PinRequested(配对编号, 客户端名, 组网地址)`；组网服务先对这个地址做 WhoIs，用户编号不是本机主人就直接拒绝、不提示输 PIN（防被分享人骗到本人级信任）。是本人才让后台模式提示“在本机设置里输入 PIN”，本机主人输入后 `ipc.SubmitPairingPin` → `HostCommand.submit_pin(配对编号, PIN)`；推流进程完成或放弃配对后调 `hostctl.PairingFinished(配对编号, 成功与否, 手机证书指纹)`，组网服务成功时把指纹和用户编号记进 `trust.json` 的已配对 iPhone，再回复等着的 `SubmitPairingPin`（PIN 错回 `PIN_WRONG`，10 秒没回报回 `UNAVAILABLE`）。iPhone 不会调 `RequestControl`：它开流（`is_launch`）时 `AuthorizeStream` 没有放行码，组网服务核对指纹和 WhoIs 用户编号都对上、且准入空闲，就走“等提示条”，提示条回报后才返回允许（这条路径最长 2 秒）。

**远程重启和兜底（R-009、R-010）**：`peer.RemoteRestart` 和 `peer.FallbackPlan` 只接受和被控端同一用户编号的请求，否则回 `PERMISSION_DENIED`（界面显示“无权操作”）。`FallbackPlan` 返回矩阵结果（能连 + 组网地址 + 用哪个程序 / 要装 Windows App + 链接 / 不支持 / 未开启），控制端按结果调起系统程序或内置 VNC 查看器。

**防火墙规则（R-005 安全基线、R-010、单向门 U-5，K-08 实现）**：规则由 `guard.FirewallFor(版本, 设置, 本人其他电脑的组网地址)` 一处算出（`src/svc/guard/firewall.go`），组网服务启动、设置或系统状态变化（`SystemChanged`）、每次组网发现后都重算，和上次不同才下发；每 60 秒按当前规则校验一次（系统升级或用户手动改了会被改回）。设备间协议 47910 永远只放行组网网段 100.64.0.0/10；推流端口在允许被控时才放行，同样只放行组网网段；兜底端口（Win 3389、Mac 5900）只在开了兜底、系统支持时放行，来源只写本人其他电脑的组网地址（同一用户编号、离线的也算，排序去重，没有本人其他电脑时不开口子）。Win：`netsh advfirewall` 按规则名建，内容变了删掉重建；开兜底时改注册表 `fDenyTSConnections=0` 打开系统远程桌面，并禁用系统自带的“远程桌面”入站规则组（`@FirewallAPI.dll,-28752`，它默认对任何地址开放）。版本从注册表 `EditionID` 读，`Core` 开头是家庭版，家庭版不放兜底口子、设置页把开关灰掉写原因。Mac：规则写进 pf 子锚点 `com.apple/onedesk`（`pfctl -a … -f -`），先放行本人电脑的 5900、再挡掉其他来源（`lo0` 除外），pf 没开时 `pfctl -e`；屏幕共享本身要用户在系统设置里打开。关掉兜底只撤我们的口子，不把系统远程桌面关回去（用户可能本来就在用），见快照已知问题。测试构建里假组网的 `System.Firewall` 把规则报给 Python 假组网，驱动按规则判断“从哪个地址能不能到哪个端口”（`FakeNet.reachable`）。

**内置 VNC 查看器（R-010、D-12，K-08b 实现）**：只在 Win 版里有，给 Win 控制 Mac 的兜底用（Mac 控制 Mac 用系统屏幕共享）。协议用 libvncclient（ADR 0001），子模块 `upstream/libvncserver` 固定 `LibVNCServer-0.9.15`、不打补丁，`tools/build/libvncclient.cmd` 编成静态库（`moonlight.cmd` 没有时先编它）：OpenSSL 用 moonlight 带的预编译库，zlib 用 Qt6Core 导出的那份（Qt 的 zlib 头带 `Z_PREFIX`），所以不多带任何 DLL。认证只接受 Apple 远程桌面认证（安全类型 30）：用户输入的是 Mac 的系统账号密码，Mac 打开屏幕共享后总会提供它；只设了 VNC 密码的那种（类型 2）不接。编码按 CopyRect、ZRLE、Hextile、Raw 申请（ZRLE 靠 zlib，Retina 屏原始像素一帧约 20 MB）。`VncSession` 把 libvncclient 的收发循环放在单独线程（它不是线程安全的，连接最多阻塞 10 秒）：界面线程只投递键鼠、读画面，循环线程每 30 毫秒内把脏区域拷进共享图像再通知界面；关窗不等线程，线程自己收尾。失败原因从 libvncclient 的日志分出：连不上 / 账号或密码不对 / 不接受账号密码登录 / 连上后断开（文字在 `errors.md` 的 `vnc_*`）。键位按用户 2026-12-09 选的“Ctrl→Command”：Ctrl 发 Command（X11 `Super_L`）、Win 键发 Control、Alt 发 Option，字符按产生的字发（Shift+1 发“!”），失焦时把还按着的键全松开；鼠标三键和滚轮。没做：剪贴板、文件传输、选显示器、全屏。窗口 `VncWindow` 先填账号密码，连上后画面等比铺满。开发时主界面在已用 `ONEDESK_IPC` 连假组网的前提下认 `ONEDESK_VNC_ADDR`，改连本机的假屏幕共享 `tools/dev/fake_vnc.py`（同样的 ARD 认证）；冒烟 `tools/dev/vnc_smoke.py` 从检查器点按钮走到键鼠到达。

**守护推流进程（R-009，K-07 实现）**：组网服务启动时拉起推流进程，等它退出，按 `daemon.Policy` 决定 1 秒后再拉起还是标“推流服务异常”停下；拉不起来（程序不在、没有控制台会话）也算一次失败。状态随 `peer.Status.host_state` 推给别的电脑：正在拉起报 `STARTING`（列表不挡），异常报 `ABNORMAL`（标签 `host_abnormal`，请求控制回 `HOST_ABNORMAL`）。Mac 屏幕前没人登录时暂停守护（推流进程是用户 LaunchAgent，拉不起来不该算失败；那时状态是“等待本机登录”），有人登录后清零重新开始。`RemoteRestart` 结束在跑的进程（它的退出不算失败）、清零计数、马上拉起；同一请求编号只执行一次。怎么拉起：Win 复制组网服务的 SYSTEM 令牌、把会话号改成控制台会话，在 `winsta0\default` 上启动组网服务旁边的 `onedesk-host.exe`；Mac 用 `launchctl kickstart -kp gui/<uid>/com.onedesk.host` 拉起登记好的 LaunchAgent（`onedesk-svc install -host`，plist 里 `RunAtLoad`、`KeepAlive` 都关，重拉只由守护定），按进程号每秒看它还在不在。开发机上找不到推流程序或没登记 LaunchAgent 时不守护，状态照旧报正常（K-01 手动起推流进程实测）。验收测试构建拉起的是占位进程（`onedesk-svc fakehost`，标准输入关了就退出），进程号写在数据目录的 `host.pid`，驱动据此结束进程。

**剪贴板和显示器（D-13）**：会话中两端主界面监听本机剪贴板的文本变化，经各自组网服务用 `peer.PushClipboard` 发给对端（只在会话中、只文本、≤ 1 MB，截断在 UTF-8 字符边界上）。接收方只认会话的另一端：被控端只收当前控制端（WhoIs 节点）的，控制端只收自己正在控制的那台的，其余回 `NOT_IN_SESSION`。被控端把内容只发给**当前控制台会话**里的后台模式写入剪贴板；控制端经 `ipc.Connect` 流里的 `clipboard` 交给发起这次会话的主界面写入。超过 1 MB 时发送方截断、带 `truncated`，接收方照常写入，发送方界面提示“只同步了前 1 MB”。显示器：切换只有一种机制——控制端组网服务为每次切换生成自己的编号，调 `peer.SwitchDisplay(切换编号, 显示器, 会话编号)`；被控端准入状态机记下会话的“当前显示器”，再经 `hostctl` 的 `switch_display_index` 让推流进程换采集的显示器（补丁 `host-switch-display`），不重开流。之后因重连、调画质重开流时，`AuthorizeStream` 回的是记下的当前显示器，不会切回原来那块。

**会话功能（R-007、D-13，K-04 实现）**：画质默认值就是 moonlight 的 `StreamingPreferences`（1920×1080、60 帧、码率按 moonlight 的默认算法，1080p60 是 20 兆比特每秒；声音推给控制端），驱动从 moonlight 源码读默认值，不另抄一份。串流工具条（`StreamToolbar`）是浮在屏幕顶部中间的置顶小窗：设备名、直连毫秒 / 中继、“剪贴板同步中”、画质、显示器（多于一块，或能改显示缩放时）、断开。调画质：只改内存里的偏好、不存盘，`interrupt()` 当前 moonlight 会话，等 `StreamSegue` 弹出后用同一台 `NvComputer`、清掉一次性放行码再开流（组网服务按会话绑定放行）；会话真正结束时改回默认值。切显示器：`ipc.SwitchDisplay` → 上面那条机制，工具条显示“已切到显示器 N”，不重开流。剪贴板：`ClipboardSync`（`src/app/session/`）监听本机剪贴板文本，控制端在 `SessionModel` 里用这次会话的编号推，被控端在后台模式（`AgentModel`，提示条显示着时）用提示条上的会话编号推；收到的写进剪贴板。防回声：记住“两边最近一次对上的文字”（推出去的或替对方写进来的），和它一样就不推——只记“写进来的”、推完清掉的话，两端在同一台电脑上（开发时）会互相推个不停（实测见到）。画质默认值在本机设置「画质默认值（控制别的电脑时）」改，立即存盘；会话中改的不动这次连接，会话结束恢复时再存。开发时主界面在已用 `ONEDESK_IPC` 连假组网的前提下认 `ONEDESK_FAKE_STREAM=1`：放行后不开 moonlight，打开替身窗口 `FakeStreamWindow`，用来验工具条走真组网服务（`tools/dev/fake_pair.py` 的 MacBook Pro 回报两块显示器，主显示器是第 2 块）。

**K-04 设计补充（2026-12-09，实现时定的，请你过目）**：

1. 显示器列表由**推流进程**回报：`hostctl` 新增 `ReportDisplays(Displays)`（每块：编号、是不是主显示器、宽、高），组网服务存下来、起名“显示器 N”加“（主）”，放进设备列表给控制端的显示器菜单。原因：Win 上组网服务跑在会话 0，看不到控制台会话的显示器；编号也必须和推流进程采集用的一致。推流进程（`src/host/`）在订阅上指令流时和之后每 10 秒列一次，变了才报（Win 列的时候要试一次桌面复制，会和正在采集的冲突，所以有会话在推时原来不列；0.1.50 起这时改成只查系统的显示器清单，开流才叫醒的屏幕也报得上来，R-044）；编号从 1 起，0 仍表示“主显示器”。Sunshine 补丁 `host-switch-display` 只给列表回调（`platf::display_names` 的顺序；Mac 配 libdisplaydevice 的分辨率、主显示器，Win 从 0.1.50 起由 `src/host/displays_win.cpp` 自己查），切显示器和开流选显示器都走 Sunshine 自带的 `mail::switch_display`，采集线程启动时先取已指定的那块。
2. 画质默认值和推流客户端证书存在 moonlight 自己的设置文件里，**没有用原设计的 `ui.json`**：moonlight 补丁 `own-settings` 把组织名、应用名改成 onedesk、设置存成 INI（Win `%APPDATA%\onedesk\onedesk.ini`，Mac `~/.config/onedesk/onedesk.ini`）。起因是实测发现 moonlight 默认把设置写在注册表里官方 Moonlight 的位置：这台电脑装过官方 Moonlight，它存的 1280×720 变成了我们的默认画质，客户端证书也和它共用。改成 INI 后两者分开；再另写一份 `ui.json` 就有两处画质默认值要同步，所以没做。代价：这个文件的格式由 moonlight 管，没有我们的 `schema_version`；窗口位置没有存。单向门 U-6 列的是 `ui.json`：自动化模式下按推荐先做，记进 spec.md「待复核」（排最前）。

**显示缩放（R-044，0.1.50）**：

1. 一次改动：主界面 `ipc.SetDisplayScale(会话的请求编号, 显示器, 档)` → 本机组网服务给这次改动另编一个号，调 `peer.SetDisplayScale` → 被控端组网服务核对是不是当前会话的控制端、有没有这块屏幕和这一档，经 `HostCommand.set_display_scale` 交给推流进程（同一编号重复送达只改一次）→ 推流进程改完，读回系统真实的样子，用 `hostctl.DisplayScaleFinished` 回报 → 结果原路返回。不成时是 `NOT_IN_SESSION`、`NO_DISPLAY`、`SCALE_UNSUPPORTED`、`SCALE_FAILED`、`UNAVAILABLE`；推流进程 10 秒没回报按 `UNAVAILABLE`（`timing.DisplayScaleReply`），控制端多等 5 秒。低于 0.1.50 的被控端没有这个方法，控制端回 `VERSION_TOO_OLD`。公网直连的会话也能改（R-036 的公网入口放行了这个方法）。
2. 三份协议的 `Display` 都加了 `scale`（现在的一档；读不出、用着自定义缩放时没有）、`recommended_scale`、`scale_steps`（从小到大，少于两档时界面不显示）。一档 `DisplayScale` 在 Win 填 `percent`，在 Mac 填 `looks_like_width`、`looks_like_height`，另一边填 0：两个系统说法不同，换算成一种就和系统设置里写的对不上。
3. 会话中更新显示器清单：放行时带一份（`peer.Allowed.displays` → `ipc.Grant.displays`），之后被控端的显示器一变（改缩放、改分辨率、插拔）就整份推过来（`peer.ControlUpdate.displays` → `ipc.ConnectUpdate.displays`），重连接回后补发一次。不只靠设备列表：公网直连的会话订不了 `WatchStatus`。界面只照推来的清单打勾，不按点击假定改成了。显示器编号由推流进程发，会话中不重排，拔掉的也占着号（`meridiandesk_host.cpp` 的 `numbered`），三处记着的“正在看第几块”就不会指到别的屏幕上；没有会话时清单一变就从 1 重排。正在看的那块拔了，推流改推清单里的第一块，主界面跟着标（`SessionModel::followDisplays`）。
4. 改回去由推流进程自己管（`src/host/scale_session.*`），组网服务崩了它也还在：会话真正结束（收到 `kick`）或指令流断开时改回会话前那一档，期间电脑前的人自己改过的不动；当时屏幕睡着、改不成的，之后每 10 秒再试；换画质、断网重连中不改回。认“改过没有”和改回都用系统自己存的数（Win 是比推荐的高几格，不用百分比：换了分辨率，同一个设置读出来的百分比就不同）。Win 改之前先把原来那档写进 `display-scale.json`（数据字典），推流进程被杀、断电后下次启动时改回，中途换了人登录就等那个人回来再改回；Mac 用的改法在进程没了以后系统自己还原，不写盘。

**自动码率（R-045，0.1.50）**：码率原来只在开流时定一次，线路送不动时就一直丢包。

1. 控制端定目标：数收到的包（moonlight 补丁 `video-ticks`，约 50 毫秒一次），按 `src/app/session/ratecontrol.*` 的规则算。没控制过的电脑从 40 兆比特每秒起，控制过的从上次稳住的值起（那次没碰到线路上限的，至少从 40 起），都不超过画质里选的，最低降到 2。连着三拍（约 150 毫秒）丢 8% 以上、一秒里大半时间在丢，或者排队一直变长，才降到线路真送到的九成；丢不到 8% 的冗余补得回来，不降。稳住以后再往上试。全部规则、试过放弃的做法在 `evidence/smooth-scale-1222/plan.md` 第 3 节。
2. 告诉被控端：经推流的控制流发消息 `0x5506`，8 字节，两个小端 32 位数：类型（2 = 码率，别的类型不理）、码率（千比特每秒，和画质里选的同一个单位，含冗余和声音）。被控端（Sunshine 补丁 `live-bitrate`、`mac-live-bitrate`）夹到 500 和开流时谈好的值之间，下一帧前用上，不断流；控制端只能往下让，绕不过画质里选的上限。
3. 被控端认不认得：在 RTSP 的 `x-ss-general.featureFlags` 里说。`0x40000000` 表示推流中能改码率；没有这一位（0.1.50 之前的版本、别的 Sunshine）控制端不发这条消息、只写日志，码率照开流时谈的，画质面板仍教人自己调低。`0x20000000` 表示每改一次要重建编码器、画面顿一下（NVENC 和 VideoToolbox 以外的编码器）：控制端就直接从谈好的码率起（记着线路上限时从那个数起），往上改至少隔一分钟。
4. 消息号和格式沿用 GPL 分叉 foundation-sunshine 的；能力位是我们加的，取高位免得和上游撞上。
5. 每台电脑上次稳在多少，记在主界面的设置文件里（数据字典 `meridiandesk/rate/`），30 天内有效。

**远程时暂停隔空投送（R-045，0.1.50）**：`ipc.Settings.pause_airdrop`（存进 `settings.json` 同名字段，默认开；主界面只在 Mac 的本机设置里显示这个开关）。开着、而且本机正在控制别人或正被控制时，组网服务（`node/airdrop.go` 管什么时候，`guard/awdl.go` 管怎么做）关掉 Mac 的 `awdl0` 接口，会话都结束后打开；期间每秒看一眼，系统又把它打开了就再关；上网走网线时不动，会话中途换到 Wi-Fi 或换回网线，10 秒内跟着关或打开。会话中改这个开关当场生效。关之前先留标记文件，组网服务崩溃后下次启动时还回去（数据字典）。

**允许被控、权限和等待登录（R-003、R-011、R-016；K-03 实现时补）**：`guard/` 把系统相关的部分藏在 `guard.System` 接口后面（控制台用户、FileVault、是否接着电源、防睡眠、防火墙规则、系统变化通知），规则是纯函数：要防睡眠 = 允许被控 且 「接着电源时不睡眠」开着 且 接着电源；权限清单 Mac 是屏幕录制、辅助功能，Win 是防火墙；Mac 没有控制台用户时状态是“等待本机登录”。Mac 的屏幕录制、辅助功能是按进程授权的（TCC），组网服务以 root 运行查不到推流进程的授权，所以由推流进程用新增的 `hostctl.ReportPermissions` 回报，组网服务记下后推给主界面和其他电脑；Win 的防火墙由组网服务自己加三条只放行 `100.64.0.0/10` 的规则（设备间协议 TCP 47910、推流 TCP 47984/47989/48010、推流 UDP 47998/47999/48000/48002），每 60 秒复查，失败时显示“去授权”，点了就重新提交设置再加一次。系统变化（登录、拔电源、授权）到了就重算一遍并推送状态和设备列表，所以授权后不用重启软件（T-R003-2；真机上推流进程授权后要不要重启看实验 E9）。请求控制时先看本机是否就绪：等待登录回 `WAITING_LOGIN`、缺权限回 `MISSING_PERMISSION`，这一步在准入状态机之外，不改第 4 步的模型。设备列表的状态标签优先级：等待本机登录 > 未开放控制 > 缺少权限 > 被控中；本机一行：未开放控制 > 缺少权限 > 可被控。开机自启：Win 注册成系统服务（失败后 5 秒重启，最多 3 次），后台模式写进 HKLM Run；Mac 是 LaunchDaemon `com.onedesk.svc` 加 Aqua LaunchAgent `com.onedesk.agent`；由 `onedesk-svc install / uninstall` 做，安装包（K-12）调用。

**断网重连（R-018）**：串流窗口检测到画面中断就进入“正在重连”，最多 60 秒内反复重连推流。组网地址（100.x）不随 Wi-Fi、热点变化，所以（证书指纹，组网地址）不变，宽限期内或推流进程还没发现断线时重连都直接放行（第 5 条），不重新弹窗、不让别人插进来；超过 60 秒结束会话，控制端显示原因。

**K-09 设计补充（2026-12-09，实现时定的，自动化模式按推荐先做，记在 spec.md「待复核」）**：

1. **谁判“正在重连”**：控制端组网服务（`node/reconnect.go`）。两个来源：到对方的 `RequestControl` 流断了（设备间连接加了 gRPC 心跳，10 秒一次、5 秒没回算断，`timing.PeerKeepalive`；换网络时 TCP 自己要几分钟才报错），或者串流窗口回报画面断了（新接口 `ipc.ReportStream{request_id, playing}`）。任一个断就进“正在重连”，用 `ConnectUpdate.reconnecting{seconds_left, peer_reachable}` 告诉主界面；两样都好了发 `ConnectUpdate.resumed`；从断开起 60 秒（`timing.ReconnectGrace`，和被控端宽限同一个数）恢复不了发 `ended{RECONNECT_TIMEOUT}`。
2. **断了的流怎么接回**：控制端每 2 秒（`timing.ReconnectRetry`）、组网状态一变就用**同一个请求编号**重开 `RequestControl`，带新字段 `resume: true`。被控端只在会话还在（会话中、宽限、收尾中）、请求编号和控制端组网地址都对得上时接回，先回 `ControlUpdate.resumed`，之后照常推 `Ended`；否则回 `Ended`（结束原因）。被控端记最近 16 次会话的结束原因（`endedLog`）：控制端断网期间被控端点了提示条上的断开，控制端回来后看到的是“对方断开了控制”，不是“重连超时”。没走准入状态机，`admission` 只加了只读的 `Attached()`，第 4 步的模型不变。
3. **串流窗口怎么重开**：主界面（`SessionModel`）认出 moonlight 的意外断流（出过画面以后再报 `displayLaunchError`，用户关窗口不报），不结束会话，回报 `playing=false`；组网服务说对方连得上（`peer_reachable`）就不带放行码重开流（会话绑定放行，第 5 条），重开没成 3 秒后再试；开成了回报 `playing=true`。网络断着时不重开，免得主窗口上“正在连接”的页面一闪一闪。
4. **界面**：照原型 `netDrop`。正在重连时盖住整个主窗口的深色遮罩：转圈、“正在重连”、“网络断了，一体远控在自动重连，不用做什么。已等 N 秒；超过 60 秒还连不上会断开并说明原因。”、“不等了，断开”；工具条状态写“正在重连”（橙）。恢复后工具条下方提示“已恢复画面（重连用了 N 秒）”。重连中结束的会话，遮罩换成“会话已断开”、原因和“回到设备列表”，设备页底部的请求卡片不再重复。moonlight 断流时自己要弹的错误框，正在重连时不弹（`MainWindow.qml`）。
5. **正在重连时点断开**：不再重连，马上“已断开：你断开了连接”；连得上对方就照常 `EndSession`，连不上就算了（被控端的宽限到点自己收起提示条），`ipc.Disconnect` 这时回成功。
6. **顺带修的 K-04 漏洞**：`SessionModel.takeSession()` 把自己的 Session 指针清空了，结果关串流窗口（应结束会话）、调画质（应重开流）的处理永远不会触发。K-04 只用替身画面验过，没发现；现在保留指针。

**K-11 设计补充（2026-12-09，实现时定的，自动化模式按推荐先做，记在 spec.md「待复核」）**：

1. **iPhone 开流不加新的准入规则**：`AuthorizeStream` 没有放行码、准入的普通检查也不放行时，组网服务看指纹是不是已配对 iPhone、WhoIs 用户编号是不是配对时记下的那个且是本机主人（`node/pairing.go` 的 `phoneAuthorize`）。都对上时，非开流的 TLS 校验直接放行；开流时替它在准入状态机里走一遍“本人自己的电脑发起请求”（`admission.Requested`，`Requester{Owner, Phone}`，请求编号 `phone-…`）：本人不用点允许，照常等提示条显示、回报后才放行，再按这次的放行码走普通的 `Authorize`。2 秒（`timing.PhoneBannerWait`）没等到就取消、回 `BANNER_FAILED`。这样 iPhone 和本人的电脑走同一条已做过模型检查的路径（被占用回 `BUSY`、关了「允许被控」回 `NOT_OPEN`、提示条“断开”照常踢掉），状态机只多一个连接方式标记 `HowPhone`（连接记录写“iPhone”）。
2. **等配对结果 15 秒，不是 10 秒**：Sunshine 判 PIN 错要等 iPhone 那边超时（`ping_timeout` 10 秒），10 秒正好卡在边上，所以 `ipc.SubmitPairingPin` 等 `PairingFinished` 最长 15 秒（`timing.PairingReply`），超时回 `UNAVAILABLE`。
3. **在等输 PIN 的配对怎么到设置页**：`ipc.Settings` 加只读字段 `pin_asks`（配对编号、iPhone 名字）；设置页本来就每 2 秒重读设置，不另开订阅。最多同时记 8 次，5 分钟（`timing.PairingPending`，和 Sunshine 的 `PAIRING_SESSION_TIMEOUT` 一样）没输就丢掉。没有在等的配对时提交 PIN 回新错误码 `PAIRING_NOT_FOUND`（“iPhone 没在等配对：先在 iPhone 的 Moonlight 里添加这台电脑，它显示 PIN 后再输入”）。后台模式的“去本机设置输 PIN”提醒（`HostEvent.pin_requested` 已经推了）随 K-10 的通知一起显示。
4. **推流进程报“配对成功”也要对得上**：`PairingFinished(ok)` 必须有对应的 `PinRequested`（那次的 WhoIs 结果）且指纹格式对，否则不记——不能凭推流进程一句话把一张证书加成本人设备。PIN 格式不对（不是 4 位数字）组网服务直接回 `PIN_WRONG`，不转给推流进程。
5. **Sunshine 一侧（补丁 `0003-host-pin-hook`）**：配对请求进来、会话登记好后先问 `hostctl.PinRequested`，拒绝就 `cancel_pairing`（iPhone 上显示配对失败，不弹 PIN）；`submit_pin` 另开线程调 Sunshine 自带的 `nvhttp::pin`（它会等 iPhone 走完配对），之前先取这次配对的客户端证书指纹。Sunshine 自己的已配对名单（`named_devices`）照样会写，但开流授权不看它，只看组网服务的 `trust.json`。
6. **取消配对**：`ipc.Unpair` 删 `trust.json` 里那部；它正在连着时按“被控端结束”收尾（提示条收起、推流断开）。设置页每部 iPhone 一行“取消配对”，先在下面展开确认（和兜底远程桌面的确认一样），不用弹窗。
7. ~~还没做：U-10 的“会话中不能改危险设置”（`IN_SESSION`）~~ K-06 已接（见「K-06 设计补充」第 4 条）。

**K-10 设计补充（2026-12-10，实现时定的，自动化模式按推荐先做，记在 spec.md「待复核」）**：

1. **通知是后台模式自己画的卡片，不用系统通知 API**（原写“系统通知（系统 API）”）：原型的通知就是右上角的卡片，快过期那条要带“去后台关闭过期”的链接；Qt 没有跨 Win、Mac 带按钮的系统通知（`QSystemTrayIcon::showMessage` 没有按钮，托盘图标也还没做）。`NoticeStack` 是后台模式里另一个顶层窗口，和提示条一样排除出屏幕采集：别人控制这台电脑时看不到主人别的电脑掉线、配对这类提醒。
2. **谁算“我的电脑”**：组网状态里用户编号等于本机、不是分享进来的、在对端缓存里（握手成功过，即装了一体远控）的另一台电脑；iPhone、没装的设备、分享给我的电脑都不提醒。
3. **只提醒“看着它掉线”的**：组网服务这次运行里见过它在线、之后看到它离线，才开始计 10 分钟（`timing.OfflineNotice`，计时器 `Clock.At` 到点再判，不靠组网状态再变）。开机时早就离线的电脑不提醒，不然每次开机都弹一串。同一次离线只提醒一次，它回来就清掉，再掉线再提醒。
4. **过期**：`net.State.KeyExpiry` 读 tailscaled 的 `Self.KeyExpiry`（零值 = 关了过期）。剩 ≤ 14 天（`timing.KeyExpiryNotice`）时提醒一次，天数向上取整；还没到时登记一个到 14 天那一刻的计时器。过期时间变了（续了登录）再提醒一次。`ipc.Account.key_expiry` 也填上了（RFC 3339，UTC）。
5. **通知不重放**：后台模式晚于通知才订阅（比如还没人登录）就收不到那一条，和系统通知一样是一次性的；不在订阅时重放，避免后台模式每次重启都弹一串旧提醒。
6. **iPhone 请求配对的提醒**：后台模式收到 `HostEvent.pin_requested` 也弹一张卡片，“「iPhone」在请求配对 / 打开一体远控，在「本机设置 → iPhone 配对」里输入 iPhone 上显示的 4 位 PIN。”组网服务只推本机主人自己的 iPhone（K-11）。
7. **颜色**：卡片上的文字链接用新令牌 `color.link`（浅色 #0066D6、深色 #4DA3FF）：深色卡片上 accent #0066D6 的对比度只有约 3:1，不到 4.5:1。
8. **在哪儿判**：每遍发现（`Node.Discover`）握手完、推设备列表之前，用这一遍拿到的组网状态判；计时器到点时读最新状态再判。不重新读是因为刚握手完就断网的电脑会被读成离线、从没“见过它在线”而漏提醒（实测时发现）。

**K-12 设计补充（2026-12-10，实现时定的，自动化模式按推荐先做，记在 spec.md「待复核」）**：

1. **验的是“签过名的清单”，不是安装包自带的签名**（单向门 U-8 的落法）：发布页放 `update.json`（版本号、更新说明、每个平台安装包的网址、大小、SHA-256）和 `update.json.sig`（发布证书私钥对清单 SHA-256 的 ECDSA P-256 签名）。组网服务只认写死在程序里的公钥（`tools/build/stamp.py` 从 `packaging/release-key.pub` 写进 `main.releaseKey`），验过清单再按清单里的大小和哈希验安装包。放弃了“直接验 MSI 的 Authenticode、pkg 的签名”：两边 API 完全不同，Win 上还要在系统证书库里找自签名证书；清单签名两边一套代码、一个公钥。安装包本身照 D-09 也签（SmartScreen、Gatekeeper 看它），但更新时不靠它判真假。
2. **防降级、防换包**：清单版本必须大于本机（`update.Compare`，忽略 `-dev` 之类后缀）；没有比本机新的（或这一版没有本平台的包）就回 `UPDATE_DOWNGRADE`（“已经是最新版本”）。安装包下载到 `ProgramData\onedesk\update`，每次下载前删掉重建成只有 SYSTEM、Administrators 能写（Mac `/Library/Application Support/onedesk/update`，0700 root）；下载完用只读、只许别人读的句柄重新打开（Win `FILE_SHARE_READ`），在这个句柄上验大小和哈希，安装程序跑完之前句柄一直开着，别人改不了、删不了这个文件。下载写到清单大小多 1 字节就停，不会被塞满磁盘。只认 https（验收测试构建另外放行回环地址上的 http）。
3. **什么时候查**：组网服务启动 1 分钟后查一次，之后每天一次（`timing.UpdateCheckFirst/Every`）；查到新版本时后台模式弹一次“一体远控 0.2.0 可以更新”（同一个版本只弹一次，和掉线提醒一样不重放），点“去更新”起一个主窗口停在本机设置（新进程带环境变量 `ONEDESK_START_VIEW=settings`：后台模式和主窗口是两个进程）。主窗口启动时、设置页每次打开时调 `ipc.CheckUpdate`：有新版本时设置页顶上多一张“可以更新”卡片，侧栏“本机设置”角标加 1（原型 `setbadge`）。更新说明和“设置都会保留”之间：中文说明以句号等收尾时直接接，否则空一格。
4. **开发构建不自动更新**：没写进公钥（自己从源码编的）时 `CheckUpdate` 回“没有”、`ApplyUpdate` 回 `UPDATE_DISABLED`（“这个版本是自己编的，不能自动更新：到发布页下载安装包”）。
5. **Win 安装包**（`tools/build/package_win.py`）：WiX 4.0.4 打一个 MSI，装到 `Program Files\OneDesk`：`onedesk-svc.exe`（MSI 的 `ServiceInstall` 注册成自动启动的系统服务 `onedesk`）、`onedesk-host.exe`（Sunshine 分叉，连同按导入表找齐的 MSYS2 DLL 和 `assets`）、`onedesk.exe`（主界面，windeployqt 带上 Qt；VC 运行库放在程序旁边，不另装运行库安装包），HKLM Run 写 `onedesk-agent` = `"…\onedesk.exe" --agent`，开始菜单一个快捷方式，`licenses\` 放每个组件的许可证原文。`MajorUpgrade`（允许降级）+ 固定的升级码：装新版本先卸旧版，`ProgramData` 里的设置、配对、状态不动；手动装上一版的安装包可以回退（deploy.md 回滚规则），防降级只管自动更新。崩溃后 5 秒重启改成服务每次启动时自己设（`setRecovery`）：MSI 的失败操作表 WiX 自己警告不可靠（WIX1149）。带上 wintun 0.14.1 共 64.3 MB（Win 上限 200 MB）。验收驱动读打好的 MSI（文件表、服务表、注册表），不在开发机上真装。
6. **“关于”的数据从哪来**：新增 `ipc.GetAbout`（版本号、提交哈希、许可证 GPL-3.0-only、源码地址、第三方组件）。版本号来自仓库根目录的 `VERSION`、提交哈希来自 git，都由 `stamp.py` 在构建时写进组网服务；第三方组件表 `src/svc/about/third_party.json` 同时给“关于”和打包脚本拷许可证原文用，一份数据不会对不上。主界面的 `AboutModel` 和 `HostModel` 分开（HostModel 已经快 200 行）。
7. **实测时修的**：组网服务拉起推流进程时把工作目录设成推流程序所在目录（`host_windows.go`）——Sunshine 按相对路径找 `assets`，装好后从服务拉起时工作目录是 System32，会找不到。
8. **还没做**：Mac 安装包（要在 macOS 上打，随 CI 的 macOS 任务）；~~正式签名~~（2026-12-10 用户已生成发布证书，`tools/release/release_key.py`，打包自动签）；~~`ApplyUpdate` 的 `IN_SESSION`~~（K-06 已接）；后台模式的代码签名校验（3e「提示条判定规则」第 2 条，发布证书已有，下一步加）；~~安装时检测 Tailscale 官方客户端~~（D-11 Win 已做：WiX 工具扩展 CloseApplication 认 `tailscale-ipn.exe`，第一次安装时在运行就弹“取消 / 重试 / 忽略”，升级不查；Mac 随 Mac 安装包）；~~T-R014-1~~（K-06 已通过）。

**K-06 设计补充（2026-12-10，实现时定的，自动化模式按推荐先做，记在 spec.md「待复核」）**：

1. **谁算被分享人**：`net.Node` 加 `Sharee`（tailscaled 的 `ShareeNode`：别人的节点、因为我把本机分享给了他才看得到），和已有的 `Shared`（分享给我的）分开。分享管理页列的就是 `Sharee` 的节点，按用户编号去重、按名字排；拿不到“邀请了还没接受”的人（要 Tailscale API 密钥，D-S2-6 不存），页面只有“已接受”。
2. **收回分享只走一条路**：总是允许名单上的人、正在排队或控制本机的非本人（不含 iPhone），他的节点都从组网状态里消失后，隔 5 秒（`timing.RevokeConfirm`，计时器到点读最新状态）还不在，才给状态机 `ShareRevoked`（结束会话、撤掉排队、删总是允许）。原设计的“会话立即结束、删名单才等 5 秒”改成都等：对方节点消失时隧道已经不通，画面送不出去，早几秒结束没有好处；一条路的话第 4 步模型不用改。只在组网 Running 时比对；5 秒内又出现（重连、网络图一时不全）就不算（补充测试 `test_brief_disappearance_keeps_always`）。
3. **在分享管理页拨“总是允许”**：新事件 `admission.AlwaysSet`。打开是危险操作（要在这台电脑前、没被控制），且对方必须是被分享人，否则回新错误码 `NOT_SHARED`（“这台电脑没分享给这个人，不能对他打开“总是允许””）——防止给不相干的账号开后门；名字取组网里的显示名。关掉不危险。正弹着他的允许弹窗时打开，等于点了允许（队首出队、`how=always`、显示提示条）。模型检查加一种故障 `toggle`（主人随时拨一次某人的开关），2,129,822 个状态，规则全部守住。
4. **会话中不能改危险设置（单向门 U-7，`IN_SESSION`）**：`danger()` 一处判：不是控制台后台模式回 `CONSOLE_ONLY`，有人在控制（包括本人）回 `IN_SESSION`。接到打开允许被控、打开兜底远程桌面、回答允许弹窗、输 PIN 配对、应用更新、打开总是允许（`SubmitPairingPin` 原来回 `PERMISSION_DENIED`，统一了）。
5. **被非本人控制时不能当跳板（单向门 U-10）**：控制者的 `how` 不是本人、不是 iPhone 时，本机设备列表只剩本机一行，`Connect`、`RemoteRestart`、`FallbackPlan` 回 `IN_SESSION`；会话结束恢复。列表在状态机处理完、发动作之前就推（同一把锁里），会话结束时后台模式看到提示条收起，列表已经恢复了。
6. **连接记录**：`Record` 动作时记下开始时间和来路，`HideBanner`（会话真正结束）时算时长、追加一行；被拒、无人响应、取消不记（原型表里的“无人响应，未连上”一行不做：表名是“谁连过”，没连上的人在控制端已有提示）。页面取最近 50 条，时间写“今天 / 昨天 / 12 月 5 日 HH:mm”，时长写“不到 1 分钟 / 23 分钟 / 1 小时 5 分钟”，“怎么进来的”是 `how_*` 文字（`src/protocol/errors.md`「分享管理」）。
7. **允许弹窗里的登录名**：`net.Who` 加 `UserLogin`（tailscaled 的 `LoginName`），`admission.Requester.Login` 带到 `ipc.Ask.who_login`。显示名谁都能改，登录名冒充不了，所以弹窗写“carol（carol@example.com）用「carol 的笔记本」”。
8. **再连同一台复用会话（第 0 步）**：控制端已经有一个连着这台的请求时，`Connect` 不新开请求，直接回原来的请求编号和放行码，流一直开到原会话结束（T-R014-1 更新后重开主界面再点连接要用到）。
9. **界面**：侧栏加“分享管理”（设备和本机设置之间，同原型）；`SharePage` + `ShareRow` + `ShareEmpty`；设计系统加 `OdCheckbox`、`OdTable`，`OdGroupCard`、`OdSectionTitle` 从本机设置页的内联组件提出来共用；令牌加 `size.ask` 400、`size.avatar` 32、`size.checkbox` 15、`size.waitbar` 4。收回分享在 Tailscale 后台做：点“收回分享”先在行下面展开说明，再点“打开后台并收回”打开分享页。
10. **还没做**：实验 E8（真 Tailscale 分享后被控端能否看到被分享人节点、`ShareeNode` 和 WhoIs 是否如设想），要第二个 Tailscale 账号；页面上“邀请已发出”状态（要 API 密钥，不做）。

**收回分享（R-006 第 5 条）**（K-06 实现时改成一条路，见「K-06 设计补充」第 2 条：结束会话也等 5 秒确认）：Tailscale 收回分享后，被分享人的节点从被控端的组网状态里消失（tailscaled 推送，通常 1～2 秒）。`admission/` 订阅组网状态变化：对应的人不再有节点可见 → 立即结束会话（`RequestControl` 流里发 `Ended{SHARE_REVOKED}`，再 `HostCommand.kick_client_cert_sha256` 断推流，等 `Kicked` 回来才收起提示条，见状态图“收尾中”）。删“总是允许”更谨慎：只在本机组网处于 Running、网络图已完整收到时比对，“此人不可见”要间隔 5 秒连续两次确认才删，并写日志——防止服务刚启动、网络图还没到齐时误删（T-R014-1）。最长约 7 秒，满足 10 秒内生效。控制端那边目标节点同时从组网状态消失，按控制端规则直接“已断开”。

### 错误码

| 错误码 | 界面文字 | 可重试 |
|---|---|---|
| `BUSY` | 正在被 {显示名} 控制 | 稍后重试 |
| `DENIED` | 对方拒绝 | 立刻可以再请求 |
| `NO_ANSWER` | 无人响应 | 立刻可以再请求 |
| `NOT_OPEN` | 未开放控制 | 否（要到对方电脑上打开） |
| `MISSING_PERMISSION` | 那台电脑缺少系统权限 | 否 |
| `WAITING_LOGIN` | 等待本机登录 | 登录后可以 |
| `VERSION_TOO_OLD` | 版本过旧，需升级到 ≥ {版本}（状态标签，不是拒绝原因） | 否 |
| `PERMISSION_DENIED` | 无权操作（另用于本机：不是控制台会话里登记的主界面程序调 `ReportBannerShown`、`AnswerRequest`，K-05） | 否 |
| `BANNER_FAILED` | 被控端提示条没能显示，为安全起见没有连接 | 是 |
| `HOST_ABNORMAL` | 推流服务异常 | 远程重启后可以 |
| `RECONNECT_TIMEOUT` | 60 秒内没能重新连上 | 是 |
| `FALLBACK_OFF` | 那台电脑没开启兜底远程桌面（`FallbackPlanReply.kind = off` 的界面文字，不是错误码） | 否 |
| `FALLBACK_UNSUPPORTED` | 不支持：系统没有远程桌面服务（`kind = unsupported` 的界面文字，不是错误码） | 否 |
| `PIN_WRONG` | PIN 不正确 | 是 |
| `ENDED_BY_HOST` | 对方断开了控制 | 是 |
| `SHARE_REVOKED` | 分享已收回 | 否 |
| `UPDATE_DISABLED` | 这个版本是自己编的，不能自动更新：到发布页下载安装包 | 否 |
| `UPDATE_SIGNATURE` | 更新包的签名不对，为安全起见没有安装 | 否 |
| `UPDATE_DOWNGRADE` | 已经是最新版本 | 否 |
| `UPDATE_HASH` | 下载的安装包和发布的不一致，为安全起见没有安装；再试一次 | 是 |
| `UPDATE_FETCH` | 连不上发布页或下载中断，检查网络后再试 | 是 |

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
| 系统账号密码（兜底远程桌面时输入） | mstsc、Mac 屏幕共享时不经过我们，由系统远程桌面自己保护；Win 控制 Mac 用内置 VNC 查看器（D-12）时经过主界面内存：只交给 Apple 远程桌面认证用一次（DH 交换后 AES-128 加密再发），交出后立刻抹掉，不落盘、不写日志，窗口里的密码框连上即清空 |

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

1. **什么时候算例外**：只有组网服务用系统 API 判定控制台会话“没有登录用户 / 已锁定 / 处于安全桌面”时（`guard.System.Console`：Win 每 250 毫秒用 `WTSGetActiveConsoleSessionId` + `WTSQuerySessionInformation(WTSSessionInfoEx)` 读会话里有没有用户、是否锁定；Mac 每秒看 `/dev/console` 属主，有人登录时再读 `ioreg -n Root` 的 `IOConsoleLocked` 和控制台用户的 `CGSSessionScreenIsLocked`）。读不出来一律按普通桌面算（要等提示条）。后台模式没在运行、没连上，**不算例外**，一律回 `BANNER_FAILED`；但控制台本来就在例外里时后台模式断开不结束会话（注销到登录界面时它随用户会话退出），由第 3 条把关。等提示条时进了例外，直接进会话中（状态图）。
   - Win 的 UAC 安全桌面判定不了：输入桌面按会话分开，会话 0 里的组网服务看不到控制台会话的。那时提示条窗口还在、只是被安全桌面盖住，离开后自己回来，不需要补出这一步；T-R012-4 真机验。
2. **只认谁的回报**：`ReportBannerShown`、`AnswerRequest`、`WatchHost` 只接受当前控制台会话里、安装时登记过的主界面程序（`node/local.go`；本机通道建连接时取对端进程：Win 命名管道 `GetNamedPipeClientProcessId` → 会话号、映像路径，和 HKLM Run 里登记的路径比；Mac `LOCAL_PEERPID` / `LOCAL_PEERCRED` → 用户、`kern.procargs2` 程序路径，和 LaunchAgent 登记的路径比）。快速切换用户后，后台会话里的后台模式订阅被拒、回报无效。取不到身份一律不算。代码签名校验随打包签名（K-12）加上，那之前靠登记路径在只有管理员能写的目录里。
3. **例外结束后要补出**：会话进行中控制台从例外回到普通桌面（解锁），组网服务对同一 `request_id` 重发提示条、`show_seq` 加一，后台模式每收到一条 `show_banner` 都在画好后带着它回报；解锁限 1 秒（R-012），从登录界面首次登录限 3 秒（后台模式要先启动，1 秒做不到；已在核验台确认，D-16，R-012 补充说明已改）。Win 刚登录时组网服务马上用该会话用户的令牌把后台模式拉进新会话（系统的登录自启有启动延迟，赶不上 3 秒），后台模式每个会话只留一个实例。超时没回报就结束会话，原因 `BANNER_FAILED`（第 4 步模型修复 F5）。
4. **提示条不进推流画面、控制方关不掉**：提示条窗口显示前就排除出屏幕采集（Win `SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)`；Mac `NSWindowSharingNone`，macOS 15 起 ScreenCaptureKit 是否认它要真机验，不认时推流补丁里排除这个窗口）；窗口不接焦点、拒绝一切关窗请求（Alt+F4、⌘W、系统发来的关闭）。T-R012-1、T-R012-3 真机验。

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
| E5：Sunshine、moonlight 的授权补丁做不成免 PIN | 低 | 高（R-005 不输 PIN） | 2026-12-08 本机实验 7 条全部通过；跨两台电脑在 K-01 再验。退路保留：首次由组网服务在两端之间自动传 PIN | Claude | 已验证（本机） |
| E3：macOS 15 屏幕录制周期确认弹窗没人点时采集中断 | 中 | 中（Mac 无人值守） | 实测后在列表里显示“需要本机确认屏幕录制”；文档说明 | 需要你的 Mac | 待实验 |
| E7：wintun 预编译驱动许可与 GPL 分发 | 低 | 中 | 发布前复核许可条款；不行就用户首次运行时从官方下载 | Claude 复核 | 待复核 |
| Win 上区分远程注入输入和本机物理输入不可靠 | 高 | 中（控制者可能点掉允许弹窗里的东西） | 会话中设置页只读、允许弹窗只在空闲时出现（会话中来的请求直接回“正在被 X 控制”）、提示条“断开”只能结束会话不会扩大权限 | Claude 实现 | 已有缓解 |
| 兜底远程桌面的防火墙规则被系统升级或用户重置 | 中 | 中 | 组网服务启动时和每 60 秒校验一次规则，不一致就重建并写日志 | Claude 实现 | 已有缓解 |
| 电脑被偷后被用来控制主人的其他电脑 | 低 | 高 | 文档写“丢了电脑先去 Tailscale 后台删设备”；2→3 再考虑远程吊销 | 你确认 | 接受 |
| 自签名发布证书泄露 | 低 | 高 | 私钥只在开发者电脑和 CI 加密变量；泄露时出过渡版本 | 你保管 | 接受 |
| 被控电脑 = 主人的组网身份：控制它的人（被分享人、共用电脑的其他系统用户）能以主人身份到达主人的其他电脑 | 中 | 高 | 被非本人控制时界面里的连接、远程重启、兜底一律回 `IN_SESSION`；兜底端口还要系统密码；残余：在本机直接运行 mstsc 等程序 | 你确认（单向门 U-10） | 部分缓解 |
| E8：Tailscale 分享后，被控端能否看到被分享人的节点、WhoIs 能否得到他的用户；“分享给我的”用哪个节点字段判断 | 中 | 高（收回分享检测、分组都靠它） | 实验确认后定字段；不行就改成按控制端请求时登记 | Claude 实验 | 待实验（K-02、K-06 开工前；K-01 不依赖它，先开工） |
| E9：macOS 授予屏幕录制后推流进程是否要重启才能采集 | 中 | 低 | 要重启就由组网服务在检测到授权变化后自动重启推流进程（R-003“不用手动重启”） | Claude 实验 | 待实验 |

## 实验证据

- E1、E2、E4、E6 已完成（ADR 0001「实验」）：组网用系统网卡、Mac 声音用系统采集、分享走后台页面、三个组件本机编通。
- **E5 已通过（2026-12-08）**：`experiments/E5/`（补丁、假授权桩、脚本 `run_e5.py`、结果 `result.md`）。在这台 Windows 上用打了实验补丁的 Sunshine（端口 49989，和本机已装的 Sunshine 分开）和 moonlight，以没配对过的身份连接，7 条用例全部符合设计：
  1. 没有放行码：TLS 阶段就被拒；
  2. 带有效放行码：出画面，放行码用掉、会话绑定（指纹，地址）；
  3. 会话中不带放行码再开流（moonlight 重连、调画质走 `/resume`）：放行；
  4. 会话中换一个客户端证书：拒绝（BUSY）；
  5. 会话中同一证书换个地址：拒绝（BUSY）；
  6. 会话结束后重用旧放行码：拒绝；
  7. 新放行码：出画面。

  实验带出来的设计改动（已改进本文和 proto）：`Allowed` 加被控端推流服务端证书；`hostctl.ServerIdentity` 加推流服务的 uniqueid（实验版 Sunshine 不配对就不保存它，每次重启都变，控制端会把它当成另一台电脑），由组网服务生成并保存；TLS 校验时“有未用放行码”也放行非开流请求。另外看到客户端被强行结束后，Sunshine 的旧会话要等它自己超时才清掉（日志里 active sessions 变成 2），单会话要靠组网服务在会话结束时发 `kick` 收尾，第 5 步写组件测试。真机跨两台电脑和跨组网账号的验证，在 K-01 曳光弹里做。
- **E10 已通过（2026-12-09）**：`experiments/E10/`（`result.md`）。C++ 两端用 Qt 自带的 QtGrpc 连本机通道（`unix://名字`，底层 QLocalSocket：Win 命名管道、Mac Unix 套接字），一元调用和服务端流都通；gRPC C++ 1.85 在 Windows 上连不了命名管道也连不了 AF_UNIX，不用它。推流进程静态链 Qt（MSYS2 `qt6-static` 6.12.1 的 Core、Network、Grpc、Protobuf）：上游托盘本来链它，我们按 ADR 0001 D-S2-4 关了托盘，所以这是新增的静态库——不加运行时 DLL，exe 变大；Mac 上用 Homebrew 的 Qt，和主界面共用打进安装包的 Qt 框架（打包时 K-12 定）；主界面用 Qt 6.11.3 的 qtgrpc 模块。Mac 一侧随 CI 和真机实测验。
- E3、E7、E8、E9 未做，进第 4、5 步前做（`.devflow/state.json` 的 `deferred`），结论回写本文件和 ADR。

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

### 主界面和原型差很多的复盘（2026-12-09）

用户在核验台看了原型、再看真主界面，问“为什么跟你给的 UI 核验风格差这么多”。对照后差在：没有侧栏和本机卡片、窗口是 moonlight 的 Material 顶栏和不透明底、列表行不是分组卡片也没有形态图标和箭头、行上多了连接按钮、检查器没有渲染图、连接数据卡和延迟曲线。

根因（按影响排）：

1. **没有任务负责窗口外壳。** 组件树画了 `MainWindow → Sidebar`，但业务组件表没有 `MainWindow`、`Sidebar`、`DeviceHero` 的行，任务清单里也没有哪片负责“换掉 moonlight 的窗口”。K-01 只把 moonlight 的首页换成设备页，窗口、顶栏、底色都还是 moonlight 的。
2. **推迟的事没有主人。** `DevicesPage.qml` 写着“窗口材质随设计系统的窗口样式一起做”（1c81776），检查器写着“渲染图、延迟曲线随 K-09 补”（87c52b2），但设计系统早已定稿、K-09 的任务行里没有这两件事。代码注释里的“以后做”不进任何清单，就没人再看。
3. **组件表有一处和原型相反。** `DeviceRow` 一行写“行上也能直接连”，实现照表做了连接按钮；原型是行上只有状态和箭头，在检查器里连。
4. **验证只看状态和文字。** 验收测试（驱动扮演主界面）只核对组网服务给的状态和文字，evidence.md 里“原型”出现 0 次；devflow 要求的原型对照在第 7 步，切片都停在第 5 步。核验台的「代码」阶段要第 7 步后才开放，所以用户一直没看到真界面。
5. **数据缺口被当成界面缺口。** 渲染图要电脑形态、曲线要连续的延迟，组网服务都没有；实现时没把它们当成接口任务，而是在界面里跳过。

已改（K-13，本次）：外壳（MainWindow、Shell、侧栏、本机卡片、Mica 材质）、列表（分组卡片、形态图标、箭头、滑动选中、行上去掉连接按钮）、检查器（渲染图、光晕、倾斜、连接路径动画、数据卡、延迟曲线、底部按钮和“···”菜单）、本机设置（居中 680、分节卡片、图标块）、向导左栏；组网服务加电脑形态和每 5 秒的延迟采样（spec.md「待复核」）。

防止再犯：

- **有界面的切片，evidence.md 必须有一张和原型同尺寸、同数据的并排截图**（`evidence/` 下 `*-vs-prototype.png`），写进 `docs/standards/ui-design.md` 和快照第 6 节。单测、验收测试全绿不算界面做完。
- **“随 K-xx 补”这类推迟必须出现在 K-xx 的任务行里**：`tools/check/deferrals.py` 扫 `src/` 的注释，找到“随 K-xx”却在 design.md 任务清单那一行里查不到所说事情的，报错（`tools/check/all.py` 跑）。
- 组件树里的每个组件都要在业务组件表里有一行、在任务清单里有主人；本次补了 `MainWindow`、`Shell`、`Sidebar`、`DeviceList`、`DeviceHero` 等行和 K-13。

### 第 5 步开工前一致性检查（2026-12-08）

无上下文子代理对照 spec、design、三个 proto、errors.md、数据字典、术语表、验收测试和刚写的 `src/svc/admission/` 查一致性：严重 7、一般 15、建议 9。

- 不用拍板的直接改了：状态机 3 处漏洞（回报前点断开、已结束请求重复送达、弹窗队列混进本人，模型同步改过并重跑通过）；状态图补转换；Ended 错误码统一；任务依赖补 E8、E9、T-C4；默认画质；术语别名；hostctl 注释。
- 要拍板的 6 项（用户 2026-12-08 在飞书回复“按推荐做”）：
  - Q1：设备列表改为订阅 `peer.WatchStatus`，不再 30 秒轮询；
  - Q2：契约补字段——`Status.filevault`、`ConnectUpdate.clipboard` 和 `queue_position`、`hostctl.PairingFinished`、`Banner.reconnecting`、`Device.open_for_control`、`Link.reason`；
  - Q3：TLS 校验对已配对 iPhone 只核对指纹和 WhoIs，“等提示条”只在开流时；
  - Q4：控制端对同一台电脑已有会话时再点连接，复用那次会话（T-R014-1 不改）；
  - Q5：K-01 改为 Win 控制 Mac，加「验收驱动层架构」；
  - Q6：版本过旧由较新一方查表、不作拒绝原因；切显示器只走 hostctl 指令并记当前显示器；兜底未开启 / 不支持只用 `FallbackKind`；剪贴板截断加 `truncated`。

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
| U-9 | 剪贴板 | 只在会话中、文本 ≤ 1 MB；2026-12-11 起只有图片时同步图片（PNG / JPEG ≤ 1.5 MB，发送方压缩）；不落盘不进日志，两个方向都同步，只收会话另一端的 | 只单向；只文本（用户要截图能粘过去，已放宽） | 复制大段文字会被截断（提示）；超大图片缩小后再传 | 成立（2026-12-11 放宽，见 spec.md 待复核） |
| U-10 | 被控电脑 = 主人的组网身份 | 沿用 D-05：一台电脑登录的是主人的组网账号，谁能操作这台电脑，谁就在组网上“是”主人；我们只在一体远控自己的界面里挡（被非本人控制时不能连其他电脑、远程重启、兜底） | 每台电脑单独的设备身份 + 自建授权（要服务器） | 残余：被分享人或共用电脑的成员可以在本机运行别的程序连主人其他电脑的组网地址（兜底端口还要系统密码）；分享电脑前要知道这一点 | 2→3 有自建控制服务器后可以改成设备级身份 |
| U-11 | 进程的权限划分 | 组网服务 SYSTEM / root；Win 推流进程以 SYSTEM 跑在用户会话，Mac 推流进程是用户 LaunchAgent；推流服务端私钥只在组网服务手里 | 全部跑在用户身份；推流进程自己存私钥 | 安装器布局、升级路径都按这个定，改了要动已装用户 | 成立 |

### 验收驱动层架构（K-01 起，2026-12-08 一致性检查 Q5）

`tests/acceptance/driver.py` 的动作要接到真实组件上，但验收用例需要“一台机器上好几台电脑、一个可控的组网、可推进的时钟”。做法：

- **一台机器跑多台电脑**：每台“电脑”是一个组网服务进程（测试构建，独立数据目录 `ONEDESK_DATA_DIR`；本机接口不用命名管道，监听回环随机端口，地址写进数据目录的 `ipc.addr`、`hostctl.addr`）。驱动层（`tests/acceptance/live.py`）扮演主界面、后台模式和推流进程，经 `testproxy`（Go，测试构建，JSON ↔ gRPC 转发，省得测试机装 grpcio）调真实的 `ipc` / `hostctl` 接口，所以用例验的是组网服务和协议的真实行为。
- **假组网**：组网服务的 `net/` 对外是一个接口（`net.Tailnet`：状态、变化通知、WhoIs、监听、拨号、登录）。发布构建只编进内嵌 tailscaled 的实现；测试构建（Go build tag `fakenet`，`net/fakenet`）连驱动层进程里的假组网服务器（`tests/acceptance/fakenet.py`，HTTP 长轮询 + 一个路由端口），由它模拟账号、设备（含 `os`：用例里的 `"mac"` 就是假组网里一台 os=mac 的设备）、分享、WhoIs、上下线。连接经路由端口转发，对端地址由服务器按令牌写进连接开头，不由拨号方自报，WhoIs 认人的路径和真组网一样。电脑的组网服务开了设备间协议端口才算上线（tailscaled 内嵌在组网服务里）。`tools/check/no_fakenet.py`（接进 `tools/test.py`）确认发布构建的依赖里没有 `fakenet`，防止测试后门进产品。
- **假时钟**：组网服务里的计时都走 `clock.Clock`（准入状态机本来就由事件带时间）；`fakenet` 构建用 `clock.Fake`，时间随假组网状态一起下发，每台电脑应用完（含到点的计时器）回报版本号，驱动等全部回报再往下读界面。推流进程不引入假时钟：会话、宽限、踢人确认这些计时都在组网服务里。
- **推流进程**：自动验收里由驱动按 `hostctl` 契约扮演推流进程那一端（订阅指令、照做踢人并回报 `Kicked`；控制端“串流窗口”拿到放行码后，以被控端推流进程的身份调 `AuthorizeStream` 开流），画面只看元数据，这样准入、提示条、踢人、F1/F2 的时序都能在单机上自动验。真推流补丁（`host-authorize-hook`、`client-skip-pin`）的出画面由实验 E5 脚本和 K-01 的真机实测（Win 控制用户的 Mac，记进 `evidence.md`）覆盖。
- **首次向导和界面**：驱动走向导背后的同一组 `ipc` 调用；QML 界面本身由组件测试和真机截图覆盖。

这些支架列进 K-01，第一片就要有。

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
| K-01 | 曳光弹：同账号的 Win 电脑在列表里看到 Mac 并点连接出画面（不输 PIN），被控端先显示最薄的提示条（后台模式 + `ReportBannerShown`），从第一片起就不存在没有提示条的推流路径 | 组网服务 net/peer/admission/ipc、推流授权挂钩、主界面设备页和串流窗口、后台模式；验收驱动层支架（假组网 `fakenet`、假时钟、`fakehost`、驱动扮演主界面，见「验收驱动层架构」） | R-002、R-004、R-005、R-012 | T-R002-1、T-R005-1 | E5 | 进行中：组网服务测试构建 + 假组网 + 驱动层已打通，T-R002-1、T-R005-1 自动验收绿；发布构建已接内嵌 tailscaled 和本机通道，推流服务端身份和 Sunshine 补丁 host-authorize-hook 已做（单机冒烟通过）；moonlight 补丁 client-skip-pin、ui-home 和主界面设备页、连接流程、后台模式提示条已做，单机假组网走通到放行（evidence.md）；还差 Win 控制 Mac 真机出画面 |
| K-02 | 列表全貌：分组、过滤、合并多节点、对端缓存、直连 / 中继和重新检测、离线、版本过旧 | peer、net、DevicesModel、检查器 | R-004、R-008、R-017、R-011 | T-R004-1～3、T-R008-1～2、T-R017-1～2、T-R011-3（FileVault 重启后显示离线，从 K-03 移来） | K-03（T-R004-2 要关允许被控）、E8（“分享给我的”分组字段） | 单机完成：8 条自动验收绿，改坏 4 处都变红；主界面分组、搜索、分段、检查器（连接路径、状态说明、中继步骤、重新检测）。还差：E8 在两个账号上确认分组字段；真机看直连 / 中继（检查器的渲染图和延迟曲线已由 K-13 补上） |
| K-03 | 首次向导、允许被控和权限引导（Mac 屏幕录制、辅助功能，Win 防火墙），开机自启、防睡眠、Mac 等待登录 | config、guard、hostctl、HostModel、WizardModel | R-003、R-011、R-016 | T-R003-1～3、T-R011-2、T-R016-1（T-R011-1 随 K-05、T-R011-3 随 K-02） | K-01、E9（T-R003-2“授权后不用手动重启”的真机部分） | 单机完成：自动验收 T-R003-1～3、T-R011-2、T-R016-1 绿；Win、Mac 系统实现和系统服务注册已写（Win 已编译，Mac 交叉编译通过）；首次向导、本机设置、权限清单单机实测（evidence.md）。还差：推流进程（Mac）调用 `ReportPermissions`、真机验 E9 和开机自启 |
| K-04 | 会话功能：默认 1080p60 主显示器、调画质、切显示器（再开流走会话绑定）、剪贴板（后台模式写入） | peer、推流补丁、StreamToolbar、后台模式 | R-007 | T-R007-1～3 | K-02 | 单机完成：T-R007-1～3 绿，补充测试 3 条；真主界面 + 假组网实测工具条、调画质、切显示器、剪贴板两个方向（0.17～0.31 秒）、断开、画质默认值；改坏 4 处都变红；推流进程回报显示器冒烟通过、Sunshine 补丁编译通过。还差真机：moonlight 断开再开流调画质、Sunshine 真切显示器、两台电脑真剪贴板、声音（T-R007-4～7） |
| K-05 | 提示条细则：断开（`Ended` 通知控制端）、不进画面、例外判定、回报来源校验、例外结束补出；Win 登录界面可连 | 后台模式、admission、guard、本机通道凭据 | R-012、R-011 | T-R012-1～3、T-R011-1、T-C4-1～3、组件测试“例外结束 1 秒 / 3 秒补出提示条” | K-03 | 单机完成：T-R011-1、T-R012-2、T-C4-1～3 自动验收绿，补出计时单元测试绿，模型检查加锁屏 / 注销和 F5 后全部符合预期；真后台模式冒烟（`tools/dev/banner_restore_smoke.py`）。还差真机：T-R012-1“关不掉”、T-R012-3“不进画面”（Mac 为主）、T-R012-4 锁屏 / UAC、Win 刚登录 3 秒补出（要装成系统服务） |
| K-06 | 分享与允许：分享页（侧栏加“分享管理”导航项，K-13 时先不显示）、允许弹窗、排队、总是允许、收回、记录、跳板限制 | admission（`AlwaysSet`）、trust、history、`node/share.go`、ShareModel、SharePage、AllowPrompt（design.md「K-06 设计补充」） | R-006 | T-R006-1～9、T-C4-4，补充 `test_share_extra.py` 9 条 | K-05、K-08（T-R006-9 要远程重启和兜底）、E8（收回分享靠节点可见性） | 单机完成（2026-12-10）：T-R006-1～9 和 T-R014-1 绿，补充 9 条绿，改坏 11 处都变红，模型加 `toggle` 故障重跑；真主界面 + 假组网实测分享管理页和允许弹窗。还差：实验 E8（真 Tailscale 分享，要第二个账号）、Mac 上的允许弹窗 |
| K-07 | 守护与远程重启 | daemon、peer | R-009 | T-R009-1～6 | K-01 | 单机完成：6 条自动验收绿，改坏 5 处都变红；主界面检查器“远程重启服务”和异常说明。还差真机：Win 以 SYSTEM 拉进控制台会话、换用户登录后推流进程要跟着换会话；Mac launchctl kickstart；被分享人远程重启得“无权操作”已由 T-R006-9 验过（K-08 起绿） |
| K-08 | 兜底远程桌面矩阵和防火墙规则（含系统自带规则组） | guard、peer、检查器按钮和说明、本机设置开关、内置 VNC 查看器 | R-010 | T-R010-1～5、T-R005-2 | K-07 | 单机完成：T-R010-1～5、T-R005-2 绿，T-R006-9 也绿了；补充测试“兜底端口只让本人其他电脑连”；改坏 7 处都变红。K-08b 内置 VNC 查看器（Win 控制 Mac）：真主界面 + 假屏幕共享冒烟 14 步全过，改坏 4 处都抓到。还差真机：Win 打开系统远程桌面并禁用系统规则组、Mac pf 锚点、矩阵每个组合真连一次（T-R010-6，含查看器连真 Mac：ARD 认证、Command 键、Retina 画面）、端口扫描（T-R005-4） |
| K-09 | 断网自动重连 | 控制端组网服务判“正在重连”并用同一请求编号接回（`node/reconnect.go`）、被控端接回和结束原因、设备间心跳、`ipc.ReportStream`、串流窗口重开流、重连遮罩和工具条状态（design.md「K-09 设计补充」） | R-018 | T-R018-1～3，补充 `test_reconnect_extra.py` 5 条 | K-04 | 单机完成（2026-12-09）。还差：真 moonlight 断流、换 Wi-Fi 的真机实测 |
| K-13 | 主界面对齐原型：窗口外壳（标题、Mica、侧栏和本机卡片）、分组卡片列表（形态图标、箭头、滑动选中）、检查器（渲染图、连接路径动画、数据卡、延迟曲线、按钮和“···”菜单）、本机设置和向导的样式；组网服务报电脑形态、每 5 秒测延迟 | 主界面 `src/ui`（MainWindow、Shell、shell/、devices/）、moonlight 补丁 ui-home（载入自己的主窗口）、`onedeskui.cpp`（Mica）、guard（形态）、node（延迟采样）、peer/ipc 契约 | R-002、R-004、R-008 | 现有验收测试保持全绿；evidence.md 并排截图 | K-02、K-04 | 单机完成（见 evidence.md「K-13」）。每个状态和原型同尺寸并排截图（evidence/k13-*-vs-prototype.png）。还差：Mac 的窗口材质和统一标题栏（要在 Mac 上做）、深色模式截图；串流中的实测帧率码率；分享管理导航项 K-06 已加（2026-12-10） |
| K-10 | 掉线和过期提醒 | net（`State.KeyExpiry`）、`node/notice.go`、后台模式 `NoticeStack`、`NoticeCard`（也显示 K-11 的“iPhone 在请求配对”提醒）（design.md「K-10 设计补充」） | R-013 | T-R013-1～2，补充 `test_reminders_extra.py` 7 条 | K-06（T-R013-2 用到分享） | 单机完成（2026-12-10）。T-R013-2 的分享用的是假组网的分享，真分享随 K-06、实验 E8 |
| K-11 | iPhone 用 PIN 配对（WhoIs 校验、配对编号、无放行码开流路径） | pairing（`svc/pairing/phones.go`、`node/pairing.go`）、hostctl、`ipc.Settings.pin_asks`、PairingPinBox、Sunshine 补丁 0003（design.md「K-11 设计补充」） | R-019 | T-R019-1～2，补充 `test_pairing_extra.py` 7 条 | K-05 | 单机完成（2026-12-09）。还差：真 iPhone 实测（T-R019-3）；后台模式的配对提醒 K-10 已接 |
| K-12 | 安装包、关于页、自动更新（防降级、同句柄验签） | `tools/build/package_win.py`、`stamp.py`、`update/`、`about/`、`node/update.go`、`AboutModel`、`UpdateCard`、`AboutSection`（design.md「K-12 设计补充」） | R-001、R-014、R-015 | T-R001-1～2、T-R014-1、T-R015-1，补充 `test_update_extra.py` 6 条 | K-06、K-08、K-11（T-R014-1 要总是允许、兜底、iPhone） | Win 部分完成（2026-12-10）：T-R001-1、T-R015-1 通过，T-R001-2 的 Win 64.3 MB（含 wintun）通过、Mac 待 macOS 打包；T-R014-1 随 K-06 通过（2026-12-10）；正式签名待用户 |
