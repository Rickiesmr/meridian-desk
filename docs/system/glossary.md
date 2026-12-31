---
group: 系统层
num: 术语
title: 术语表
summary: 中文业务词和代码命名的对照。第 1 步边问边建，第 3 步填齐代码命名；之后代码、文档、界面里的叫法都以它为准。
产出: docs/system/glossary.md
---

## 术语

| 业务词 | 代码命名 | 含义（说清边界） | 不要叫成 | 来源 |
|---|---|---|---|---|
| Meridian Desk | `meridiandesk`（0.1.33 及以前是 `onedesk`，specs/004 改名；Mac 包标识 `com.onedesk.*` 和发布证书主题 `OneDesk Release` 不改） | 用户确认的产品显示名，早期版本使用工作名「一体远控」 | — | D-10、R-023 |
| 控制端 | `controller` | 发起远程控制、看画面的那台电脑 | 客户端、主控 | 附件、D-01 |
| 被控端 | `host`（设备间协议里的被控一方；推流进程另叫 `meridiandesk-host`） | 被远程控制的那台电脑；同一台电脑可以同时是控制端和被控端 | 主机、服务端、Host | 附件、D-01 |
| 允许被控 | `allow_control` | 本机设置里的开关；关闭时别人看得到这台电脑但连不了 | 开放主机 | R-003 |
| 组网 | `net`（模块 `src/svc/net/`） | 内嵌的 Tailscale 虚拟局域网，每台电脑一个固定的 100.x 地址 | VPN、内网穿透 | R-002 |
| 组网账号 | `person_id`（Tailscale 用户编号） | 登录组网用的 Tailscale 官方账号；也是本软件里“人”的身份 | 用户名、软件账号 | D-05 |
| 退出登录 | `Logout`（接口 `ipc.Logout`、`net.Tailnet.Logout`；界面 `AccountSection`） | 本机设置「组网账号」里的操作：作废本机的组网登录，回到登录向导，可以换账号 | 注销、登出 | R-042 |
| 我的电脑 | `Device.group = mine` | 和本机同一个组网账号的电脑（含本机，本机另标 `is_self`） | — | R-004 |
| 分享 | `share` | 把自己的一台电脑给另一个组网账号使用；只给那一台 | 共享、授权 | R-006 |
| 被分享人 | `grantee`；组网字段 `net.Node.Sharee`（沿用 tailscaled 的 `ShareeNode`：因为我把本机分享给他才看得到的节点） | 收到分享的那个人 | 访客 | R-006、K-06 |
| 分享管理 | `SharePage`、`ShareModel`（接口 `GetShares`、`SetAlwaysAllow`、`SharePageUrl`） | 主界面侧栏的一页：分享这台电脑（打开 Tailscale 后台）、已分享给谁和总是允许开关、最近谁连过 | 共享设置 | R-006、K-06 |
| 邀请别人控制 | `ThisDeviceCard.inviteRequested`（打开 `SharePageUrl`） | 分享管理页的主按钮：在浏览器打开 Tailscale 里这台电脑的分享窗口，复制邀请链接发给对方（R-029） | 打开分享页 | R-029 |
| 邀请链接 | `invite.js`（`https://login.tailscale.com/admin/invite/<码>`） | Tailscale 给的分享邀请网址，对方用它接受分享 | 分享链接 | R-029 |
| 远程协助剪贴板识别 | `InviteWatcher.enabledPref`（`share/clipboardInvite`） | 本机设置开关，默认开：复制到别人发来的邀请链接时，主界面顶上提示一键接受 | 剪贴板检测 | R-029 |
| 代理软件的虚拟网卡 | `Account.proxy_tun`、`guard.ProxyTun`、`ProxyTunNotice` | Clash Verge（mihomo）、sing-box、v2rayN 等开 TUN 模式时建的网卡，会把远程连接送进代理；设备页提醒绕开 | TUN、虚拟网卡模式 | R-030 |
| 复制绕开设置 | `ProxyTunNotice.bypass` | 一段让组网地址（100.64.0.0/10）和 Meridian Desk 直连的代理软件设置，用户自己粘进代理软件 | 一键修复 | R-030 |
| 收到文件 | `FileReceiver`、`FileToast`、peer `PushFileChunk`、`ConnectUpdate.file_chunk` | 旧版本（0.1.51 及以前）的被控电脑发来的文件，控制端会话中自动存进「下载」，串流画面右下角提示 | 下载 | R-031 |
| 文件传输（窗口） | `FileTransferWindow`、`FilePaneView`（一栏）、`FileTransfer`、`FilePane`、`FileStore`（读写）、`FileServer`（被控端后台模式）；peer 和 ipc `DoFile`（`FileCall` / `FileReply`） | 控制端单独的窗口：左边本机、右边对方，互相传文件和文件夹；0.1.52 起代替发送浮窗和工具条面板 | 共享文件夹、网盘、上传 | R-047 |
| 传输列表 | `TransferQueue`、`TransferList`、`TransferRow` | 文件传输窗口下半截：每项的进度、暂停、继续、取消 | 任务队列、下载管理 | R-047 |
| 公网直连 | `direct` 包（`src/svc/direct/`）、`node/direct.go`；ipc `SetDirect`、`Shares.direct`、`ConnectRequest.direct_code`；peer `ControlRequest.pin` | 不经 Tailscale，控制端经被控端的公网 IPv6 地址直接连它；被控端在分享管理页打开，凭连接码和 PIN 连 | IPv6 模式、外网直连、P2P | R-036 |
| 连接码 | `direct.Code`（`MD1-` 开头） | 公网直连时被控端给出的一串字：里面是它的公网 IPv6 地址、端口和证书指纹，控制端靠它找到并认出那台电脑 | 邀请码、ID、地址 | R-036 |
| 登录等待页 | `LoginWaiting`、`WizardModel.loginDeadline` | 点了登录、浏览器里还没授权完时向导里的卡片 | — | R-032 |
| 复制登录链接 | `WizardModel.copyLink` | 把这次的 Tailscale 登录地址复制下来，换个浏览器打开 | — | R-032 |
| 登录名 | `UserLogin` / `who_login` | 组网账号的登录名（邮箱）；允许弹窗里和显示名一起写，显示名能改、登录名冒充不了 | 用户名 | K-06 |
| 跳板限制 | `hijacked`（`node/share.go`） | 被非本人（不含已配对 iPhone）控制时，本机只列自己、不能连别的电脑、不能远程重启或兜底别的电脑，防止借这台电脑去碰主人的其他电脑 | 横向移动 | 单向门 U-10、K-06 |
| 会话 | `session` | 一次从连上到断开的远程控制 | 连接（连接指网络层面） | R-007 |
| 控制者显示名 | `controlled_by`、`who` | 提示条、占用提示里“谁在控制”的写法：人名用组网账号的显示名，提示条上再带控制端电脑名，例“alice（书房电脑）正在控制这台电脑”；占用提示只写人名，例“正在被 bob 控制” | 只写电脑名、写 IP | R-006、R-012；2026-12-08 第 2 步测试评审 |
| 直连 / 中继 | `Link.kind`：`direct` / `relay` | 两台电脑之间的数据是点对点走，还是经 Tailscale 的中继服务器转发 | P2P / 转发 | R-008 |
| 防窥模式 | `PrivacyCover`、`CodeRain`（`src/ui/host/`）；设置 `host/privacyCover` | 被控时这台电脑每块屏幕盖上满屏代码的「AI 操作中」画面，电脑前的人看不到对方在做什么，控制的人不受影响 | 隐私屏、黑屏模式 | R-037 |
| 推流程序（Mac） | `Meridian Desk Host.app`，包标识 `com.onedesk.host`，程序 `meridiandesk-host`；放在 `Meridian Desk.app/Contents/Helpers/` | Mac 上被控时采集画面、注入键盘鼠标的程序。屏幕录制、辅助功能授权给它，系统设置的列表里显示这个名字 | Sunshine、助手程序 | R-038、R-040 |
| Mac 安装包 | `dist/Meridian-Desk-<版本>-mac-arm64.pkg`，`tools/build/package_mac.sh`，`packaging/mac/` | 只给 M 芯片、macOS 27.2 以上的 .pkg，装到「应用程序」，装完自动打开首次向导 | dmg、安装镜像 | R-038 |
| 绕过本机 VPN | `vpnbypass`（`src/svc/net/vpnbypass/`）、`tsnode.runVPNBypass`；状态文件 `vpn-bypass-routes.json`；Mac：`followPhysical`（`src/svc/net/tsnode/physroute.go`） | Windows 连着全隧道 VPN 时，组网服务给对方电脑的公网地址和组网中继服务器逐个加经网线网卡的路由，直连和就近中继不被 VPN 挡住；VPN 断开或服务退出时删掉。Mac 上是把组网的套接字绑到 Wi-Fi / 网线 | VPN 分流、路由绕行 | R-501～R-505 |
| 正在建立直连 | `Link.settling`、界面的 `linkKind: "linking"`；`linkWatch`（`src/svc/node/linkwatch.go`） | 刚上线、或刚从直连掉下来，30 秒以内还没有直连：两边在找直连的路，数据先经中继走。满 30 秒还没通就写“中继” | 连接中、打洞中 | R-008 |
| 换端口重新打洞 | `node.relayWatch`（`src/svc/node/repunch.go`）、`net.Tailnet.Repunch`、`net.Node.PublicV6`；Tailscale 补丁 repunch-port | 某台电脑连续 3 分钟以上走中继、两头都有公网 IPv6 时，组网服务换一个本地端口重新打洞，绕开路上路由器坏掉的连接记录 | 重连、重启网络 | R-008 |
| 推流服务 | `meridiandesk-host` | 被控端负责采集画面声音、编码发出的部分（源自 Sunshine） | Sunshine（代码和文档里不再直接用上游名称指功能） | R-009 |
| 守护 | `daemon`（模块 `src/svc/daemon/`） | 监控推流服务、异常时自动重启的部分 | 看门狗 | R-009 |
| 系统服务 | `meridiandesk-svc` | 开机即运行的后台部分，负责组网和守护；推流崩溃时它仍在。设计文档和协议注释里叫它“组网服务”，指同一个进程（界面和用户文档只用“系统服务”） | 后台进程、daemon | 评审意见 2；2026-12-08 一致性检查 |
| 推流工作进程 | `meridiandesk-host` 进程 | 采集、编码、发送画面声音的进程，由守护拉起；设计文档和协议注释里简称“推流进程” | 推流服务进程 | 评审意见 2 |
| 内置 VNC 查看器 | `VncSession`、`VncView`、`VncWindow`（`src/app/vnc/`、`src/ui/vnc/`） | Win 控制 Mac 时，软件自带的屏幕共享查看器：连那台 Mac 系统自带的屏幕共享，用 Mac 的账号密码登录（D-12）；界面上叫“屏幕共享窗口” | 内置远程桌面、VNC 客户端 | D-12 |
| 兜底远程桌面 | `fallback_desktop`、`FallbackPlan` | 推流服务修不好时用的远程桌面：系统自带的（Mac 屏幕共享、Win 远程桌面），Win 控制 Mac 时用软件内置的屏幕共享查看器（D-12） | 备用通道、RustDesk | D-04 |
| 主界面 | `meridiandesk`（moonlight-qt 分叉） | 用户看到的窗口：设备列表、设置、分享管理、首次向导、串流窗口 | 客户端 | design.md 3b |
| 后台模式 | `Agent` | 主界面关窗后常驻菜单栏 / 托盘的部分，负责提示条、允许弹窗、通知、剪贴板写入 | 托盘程序、守护 | design.md 3b |
| 托盘图标 | `TrayIcon`（`src/app/agent/trayicon.*`） | 后台模式在 Windows 任务栏通知区域放的 Meridian Desk 图标：单击打开主界面，右键菜单「打开 Meridian Desk」「重启」「退出」（2026-12-11 加重启和退出）；可在系统设置里收进隐藏的图标 | 系统托盘程序、状态栏图标 | R-033 |
| 被控提示条 | `Banner` | 被控时后台模式显示的窗口，显示后才放行推流；2026-12-12 起看不见（1 像素透明，用户不要蓝色胶囊条），原来是屏幕顶部写谁在控制、带“断开”的胶囊条 | 水印、通知 | R-012、D-15 |
| 控制中心 | `TitlePill`（标题栏按钮）、`ControlMenu`（菜单）、`MenuPanel`（展开的卡片）、`StreamWindow`（C++，贴着串流窗口走） | 远程窗口标题栏上的按钮和它弹出的菜单：切屏幕、画质、显示器、文件传输、最小化、全屏、断开 | 工具箱、设置 | R-046 |
| 标签页 | `SessionTab`、`SessionTabs`、`TitleTabs`（`src/ui/session/`） | 远程窗口上的一排标签，一台正在控制的电脑一个，点一下换到那台；最后一个加号回设备列表 | 选项卡、多开 | R-602 |
| 画面进程 | `SessionLink`（`src/app/session/`）、`SessionWindow.qml` | 装着一台电脑画面的单独进程，由主程序拉起；界面上不出现这个词 | 子窗口 | specs/006 design.md |
| 标签管理 | `SessionHub`（`src/app/session/`） | 主程序里管“有哪些标签、谁在前面”的部分，起、停画面进程 | 会话池 | specs/006 design.md |
| 串流工具条 | `StreamToolbar`、`StreamBar`（`src/ui/session/`） | 只在全屏时有：屏幕顶部中间的小条，写连的是哪台、直连还是中继，放着控制中心、最小化、退出全屏、断开（R-007、R-046） | 控制栏、菜单栏 | R-007、design.md 3b |
| 工具条把手 | `StreamToolbar` 收起状态（`src/ui/session/`） | 串流工具条平时收到屏幕顶上，只露一颗深色小胶囊；鼠标移上去整条滑下来，移开一会儿收回（2026-12-11 用户反馈） | 顶部热区 | R-007 |
| 窗口 / 全屏、最小化 | `SessionModel.toggleWindowed`、`minimizeStream`；moonlight `Session::requestWindowAction` | 串流时不断开就回到本机：把串流画面缩成普通窗口或收进任务栏，再点一次回来 | 缩放 | R-007 |
| 收起侧栏 | `SidebarToggle`（`src/ui/shell/`） | 侧栏最底下的按钮：一键收成只剩图标、再点张开；默认张开，记在本机 | 折叠菜单 | 2026-12-11 用户反馈 |
| 画质默认值 | `StreamingPreferences`（moonlight）、`SessionModel.defaultQuality` | 控制别的电脑时默认用的分辨率、帧率、码率，默认 1920×1080、60 帧、20 兆比特每秒；码率是最高值，实际用多少由自动码率定（R-045）；在本机设置里改。工具条里改的只影响那一次连接 | 默认分辨率设置 | R-007 |
| 自动码率 | `RateControl`（`src/app/session/ratecontrol.h`）；控制消息 0x5506 | 控制端按收包情况（丢包、排队）判断线路送不送得动，请被控端的编码器随时降、稳住了再往上试，不断开重连；画质里选的码率是最高值 | 自适应、ABR | R-045 |
| 匀速显示 | `Pacer`（moonlight 补丁 frame-pacing） | 控制端按屏幕刷新的节奏一帧一帧放画面，把网络有早有晚的到达抹平；线路平稳时多等 3～8 毫秒，抖的线路 10～22 毫秒 | 垂直同步（只管不撕裂） | R-045 |
| 暂停隔空投送 | `pause_airdrop`；`guard/awdl.go` | 远程控制或被控期间停掉 Mac 的 awdl0 接口（隔空投送、接力、隔空播放共用），结束后还回去；用网线时不动 | 关闭隔空投送（系统设置里那个开关我们不碰） | R-045 |
| 剪贴板同步 | `ClipboardSync`（`src/app/session/`）、`PushClipboard` | 会话中一端复制的文字、图片（含单独一个图片文件）自动出现在另一端的剪贴板，两个方向；文字最多 1 MB，图片压到 1.5 MB 以内 | 共享剪贴板 | D-13、U-9 |
| 显示器回报 | `ReportDisplays`（hostctl） | 推流进程把能采集的显示器（编号、是不是主显示器、分辨率）告诉组网服务，控制端的显示器菜单用它；名字统一叫“显示器 N”，主显示器加“（主）” | — | D-13，K-04 设计补充 |
| 显示缩放 | `display_scale`、`DisplayScale`（hostctl、peer、ipc）；界面 `ScalePicker`（`src/ui/session/`） | 被控电脑系统设置里“文字、窗口显示多大”那一项：Win 是百分比（150%），Mac 是“看起来像 1440 × 900”。远程时在显示器面板里改，会话结束改回去；像素数（分辨率）不变 | 分辨率、DPI、画面缩放（控制端把画面放进窗口时的拉伸，不是它） | R-044 |
| 虚拟显示器 | `virtual_display`（`src/host/`）、`vdisplay`（安装包里的驱动文件夹） | 被控的 Windows 电脑一块显示器都没有时，会话期间临时加的一块假屏幕 | 假负载、虚拟屏 | R-048 |
| 控制台例外 | `Console`（`ConsoleLocked`、`ConsoleNoUser`；`ConsoleDesktop` 是普通桌面） | 被控端屏幕停在锁屏或登录界面：后台模式画不出提示条，组网服务不等提示条就放行；只按系统 API 判定，后台模式没在跑不算 | 无人模式、免提示 | R-011、R-012 补充说明、D-16 |
| 补出提示条 | `restoring`、`TimerRestore`；第几次显示 `show_seq` | 控制台从例外回到普通桌面时组网服务重发提示条，解锁限 1 秒、刚登录限 3 秒等后台模式带这次编号回报，没等到就结束会话 | 重显、刷新提示条 | D-16、K-05 |
| 允许连接弹窗 | `AllowPrompt` | 被分享人请求时在被控端弹出的询问，60 秒无人点按无人响应处理 | 授权框 | R-006 |
| 准入 | `admission` | 组网服务判断一次控制请求能不能进来的那套规则：开放与否、单会话、排队、总是允许 | 鉴权、认证 | design.md 3d |
| 总是允许 | `always_allow` | 电脑前的人对某个被分享人勾选后，此人以后请求不再弹窗；收回分享时清除 | 白名单、信任 | R-006 第 3、5 条 |
| 放行码 | `grant_token` | 准入通过后发给控制端的一次性凭据，60 秒内、用一次、绑定证书指纹和组网地址，放进开流请求；用掉后会话期间认这一对指纹和地址 | 令牌、密码 | design.md 3d |
| 正在重连 | `reconnecting` | 控制端会话里画面或到对方的连接断了、组网服务在自动接回的状态，最多 60 秒（`ConnectUpdate.reconnecting`、`SessionModel.reconnecting`） | 重新连接中 | R-018 |
| 接回会话 | `resume` | 断网后控制端用同一请求编号重开 `RequestControl`，被控端把它接到还在的会话上（`ControlRequest.resume`） | 恢复会话 | R-018 |
| 重连宽限 | `reconnect_grace` | 推流断开（断网、调画质、切显示器）后被控端保留会话 60 秒，同一控制端再开流直接放行 | 断线保持 | R-018 |
| 重新检测 | `ipc.Recheck`、`DevicesModel.recheck` | 检查器上的按钮：马上对那台电脑测一次连接，看现在是直连还是中继、延迟多少；2 分钟内列表以这次结果为准 | 刷新、重测 | R-008 |
| 电脑形态 | `form_factor`（`peer.HelloReply`、`ipc.Device`） | 台式机、笔记本、Mac mini、iMac 四种，决定列表图标和检查器的渲染图；Win 有电池算笔记本，Mac 看机型标识 | 设备类型、机型 | 主界面对齐原型 |
| 延迟采样 | `Link.latency_samples` | 组网服务每 5 秒 ping 一次在线电脑记下的延迟，最近 12 个（一分钟），检查器画延迟曲线 | 心跳、测速 | R-008、主界面对齐原型 |
| 对端缓存 | `peers.json` | 组网服务记下的每台装了一体远控的电脑的上次握手结果，重启后列表仍能显示离线的电脑 | 设备库 | design.md 3c |
| 安装编号 | `install_id` | 每次安装生成的 UUID，用来把同一台电脑的多个组网节点合成一行 | 设备 ID、机器码 | R-004 |
| 设备间协议 | `peer`（`meridiandesk.peer.v1`） | 两台电脑的组网服务之间说话的接口，组网 TCP 47910 | 私有协议、API | design.md 3d、单向门 U-1 |
| 本机接口 | `ipc`（`meridiandesk.ipc.v1`） | 主界面和组网服务之间的接口（命名管道 / Unix 套接字） | 后端 API | design.md 3d、单向门 U-7 |
| 推流授权 | `hostctl.AuthorizeStream` | 推流进程每来一个连接就问组网服务能不能放行，代替 Sunshine 的配对名单 | 配对检查 | 单向门 U-2 |
| 状态标签 | `Device.label` | 设备列表上一行的状态文字；正常时为空，取值见 `src/protocol/errors.md` | 状态码 | R-004 |
| 连接记录 | `history` | 被控端本机记下的“谁在什么时候连了多久”，分享管理页显示 | 日志、审计 | R-006 |
| 信任名单 | `trust.json` | 总是允许的人、配对过的 iPhone | 白名单 | 数据字典 |
| 配对 PIN | `ipc.PinMessage.pin`、`HostCommand.submit_pin` | iPhone 的 Moonlight 添加这台电脑时显示的 4 位数字，本机主人在本机设置「iPhone 配对」里输入 | 验证码、密码 | R-019 |
| 等输 PIN 的配对 | `PinAsk`（`ipc.Settings.pin_asks`、`HostEvent.pin_requested`） | 本机主人自己的 iPhone 发起、还没输 PIN 的那次配对；别人的 iPhone 发起的直接拒绝，不算 | 配对请求弹窗 | R-019、K-11 |
| 已配对 iPhone | `pairing.Phone`、`ipc.PairedPhone`、`trust.json` 的 `paired_phones` | 输过 PIN、记下证书指纹和配对时用户编号的 iPhone；连进来时提示条照常显示，取消配对后要重新输 PIN | 信任设备 | R-019、K-11 |
| 通知 | `Notice`（`ipc.HostEvent.notice`）、`NoticeStack`、`NoticeCard`（`src/ui/host/`） | 后台模式在屏幕右上角弹的卡片：我的电脑掉线、本机组网登录快过期、本人 iPhone 在请求配对；12 秒后自己消失 | 系统通知、推送、弹窗 | R-013、R-019 |
| 组网登录过期 | `KeyExpiry`（`net.State`、`ipc.Account.key_expiry`） | Tailscale 给每台电脑的登录（节点密钥）设的到期时间，到期后这台电脑掉出组网；剩 14 天以内提醒，可在 Tailscale 后台关闭过期 | 密钥过期、证书过期 | R-013 |
| 自动更新 | `update`（`src/svc/update/`）、`ipc.CheckUpdate`、`ipc.ApplyUpdate` | 组网服务每天查一次发布页，有比本机新的版本就通知；本机主人在本机设置点“更新”后下载、验签、安装，设置和配对都保留 | 升级、热更新 | R-014、U-8 |
| 更新清单 | `update.json`、`update.json.sig`（`update.Manifest`） | 发布页上说明最新版本的文件：版本号、更新说明、各平台安装包的网址、大小和 SHA-256，附发布证书私钥的签名 | 版本文件、配置 | R-014、U-8 |
| 发布证书 | `releaseKey`（`packaging/release-key.pub`，私钥不进仓库） | 开发者本人生成的一把签名密钥：签安装包和更新清单；程序里写死它的公钥 | 证书文件、开发者账号 | D-09 |
| 安装包 | `Meridian-Desk-<版本>-win-x64.msi`、`Meridian-Desk-<版本>-mac-arm64.pkg`（`tools/build/package_*.py`） | 一个文件装上组网服务、推流、主界面三个组件 | 安装程序、setup | R-001 |
| 关于 | `ipc.GetAbout`、`about`（`src/svc/about/`）、`AboutModel`、`AboutSection` | 本机设置最下面一节：版本号、提交哈希、许可证、源码地址、第三方组件和许可证原文 | 版本信息、帮助 | R-015 |
| 改名（电脑名） | `RenameDevice`（本机 IPC）、`Rename`（设备间协议）、`DeviceName`（检查器） | 在检查器里改一台电脑的名字；名字就是组网里的机器名（tailscaled 的 Hostname），改了别的电脑和 Tailscale 后台都跟着变。只能改本机和“我的电脑”里的 | 备注名、昵称 | R-027 |
| 远程重启服务 | `RemoteRestart` | 本人在控制端让被控端的推流进程重新拉起、清零失败计数 | 重启电脑 | R-009 |
| 推流服务异常 | `HOST_STATE_ABNORMAL` / `host_abnormal` | 5 分钟内 3 次启动后 30 秒内退出，停止自动重启 | 崩溃、宕机 | R-009 |

## 容易混的词

| 词 | 和谁容易混 | 区别 |
|---|---|---|
| 会话 | 连接 | 连接指组网层面两台电脑通不通；会话指一次远程控制 |
| 组网账号 | 本机主人 | 组网账号是身份；本机主人是“这台电脑软件里登录的那个组网账号” |

## 改名记录

无（2026-12-08 第 3 步填齐代码命名，并新增设计里出现的词）
