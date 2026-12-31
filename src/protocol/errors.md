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
| `MUTUAL_CONTROL` | 这两台电脑正在连接：一台控制另一台时不能反过来控制，先断开再连 | 断开后 | ipc.Connect、ipc.FallbackPlan：对方正在控制本机；RequestControl：收到请求的电脑正在控制（或正在请求控制）发起的那台 | R-006 |
| `DENIED` | 对方拒绝 | 是 | RequestControl（等提示条时点了断开也回它） | R-006 第 2 条 |
| `NO_ANSWER` | 无人响应 | 是 | RequestControl | R-006 第 2 条 |
| `CANCELED` | 已取消请求 | 是 | RequestControl | — |
| `NOT_OPEN` | 未开放控制 | 否 | RequestControl | R-004 |
| `MISSING_PERMISSION` | 那台电脑缺少系统权限 | 否 | RequestControl | R-003 |
| `WAITING_LOGIN` | 等待本机登录 | 登录后 | RequestControl | R-011 |
| `VERSION_TOO_OLD` | 版本过旧，需升级到 ≥ {} | 否 | 由 Hello 的 min_app_version 推出，主要作状态标签；本机 ipc.Connect 对版本不兼容的电脑也回它（按钮本就灰着，防御）；ipc.SendFileChunk：控制端是 0.1.7 之前的版本、收不了文件（R-031）；ipc.SetDisplayScale：被控端低于 0.1.50（R-044） | R-017、D-14 |
| `PERMISSION_DENIED` | 无权操作 | 否 | RemoteRestart、FallbackPlan、SwitchDisplay、Rename | R-006 第 6 条、R-027 |
| `NAME_EMPTY` | 名字不能为空 | 否 | RenameDevice、Rename | R-027 |
| `NAME_TOO_LONG` | 名字最多 63 个字 | 否 | RenameDevice、Rename | R-027（Tailscale 机器名的上限） |
| `CONSOLE_ONLY` | 要在这台电脑前操作 | 否 | 本机 IPC 危险操作（打开允许被控 / 兜底、回答允许弹窗、打开总是允许、输 PIN、应用更新）的调用方不是当前控制台会话里的主界面 | 单向门 U-7 |
| `LOGOUT_FAILED` | 没能退出登录：连不上 Tailscale 的服务器，检查网络后再试 | 是 | Logout | R-042 |
| `IN_SESSION` | 正在被控制，结束后再改 | 稍后 | 本机 IPC 危险操作；本机被非本人控制时的 Connect、RemoteRestart、FallbackPlan | 单向门 U-7、U-10 |
| `BANNER_FAILED` | 被控端提示条没能显示，为安全起见没有连接 | 是 | RequestControl、RequestControl 的 Ended | R-012、单向门 U-4 |
| `HOST_ABNORMAL` | 推流服务异常 | 远程重启后 | RequestControl | R-009 |
| `RECONNECT_TIMEOUT` | 60 秒内没能重新连上 | 是 | 串流窗口；RequestControl 的 Ended | R-018 |
| `FALLBACK_OFF` | 那台电脑未开启兜底远程桌面：要先在那台电脑的「本机设置」里开启 | 否 | 不是错误码：FallbackPlanReply.kind = off 时界面显示这句 | R-010 |
| `FALLBACK_UNSUPPORTED` | 不支持：系统没有远程桌面服务 | 否 | 不是错误码：FallbackPlanReply.kind = unsupported 时界面显示这句 | R-010 |
| `NOT_SHARED` | 这台电脑没分享给这个人，不能对他打开“总是允许” | 否 | SetAlwaysAllow（打开时对方不在分享名单里，K-06） | R-006 第 3 条 |
| `PIN_WRONG` | PIN 不正确 | 是 | SubmitPairingPin | R-019 |
| `PAIRING_NOT_FOUND` | iPhone 没在等配对：先在 iPhone 的 Moonlight 里添加这台电脑，它显示 PIN 后再输入 | 是 | SubmitPairingPin | R-019 |
| `ENDED_BY_HOST` | 对方断开了控制 | 是 | RequestControl 的 Ended | R-012 |
| `SHARE_REVOKED` | 分享已收回 | 否 | RequestControl 的 Ended | R-006 第 5 条 |
| `RATE_LIMITED` | 请求太频繁，稍后再试 | 稍后 | RequestControl | 安全设计 |
| `GRANT_INVALID` | 放行已失效，请重新连接 | 是 | AuthorizeStream、RequestControl 的 Ended（放行码 60 秒没用） | 安全设计 |
| `TOO_LARGE` | 复制的内容太大，只同步了前 1 MB | 否 | ipc.PushClipboard：截断后照常同步了前 1 MB，回它让发送方界面显示这句（不算失败）；peer.PushClipboard：收到超过 1 MB 的（对方没截断），不写入 | 单向门 U-9 |
| `NOT_IN_SESSION` | 没有进行中的会话 | 否 | PushClipboard、SendFileChunk / PushFileChunk（含不是会话另一端发来的）、OfferFiles、DownloadFile / RequestFile、SwitchDisplay、SetDisplayScale | D-13 |
| `FILE_TOO_LARGE` | 文件太大，一次最多发 2 GB | 否 | ipc.SendFileChunk、peer.PushFileChunk、OfferFiles（R-035 放上去的文件）：文件声明的大小超过 2 GB，或一块超过 1 MB；发送前就拒，不发数据 | R-031 |
| `TRANSFER_BROKEN` | 文件没发完，传输断了，请重新拖一次 | 是 | ipc.SendFileChunk、peer.PushFileChunk：块的起点和上一块对不上、没见过的传输编号、接收方的主界面没在收；R-035：被控端没点下载的传输、一分钟没有下一块、ipc.DownloadFile 的下载断了 | R-031 |
| `FILE_GONE` | 对方已经移除了这个文件 | 否 | ipc.DownloadFile、ipc.FetchFile、peer.RequestFile：要下载的文件已经不在对方的“文件传输”清单里（控制端移除了，或被控端会话已换） | R-035 |
| `TOO_MANY_FILES` | 最多放 50 个文件，先移除一些 | 否 | ipc.OfferFiles、peer.OfferFiles：放上去的文件超过 50 个 | R-035 |
| `NO_DISPLAY` | 那台电脑没有这块显示器了，可能刚拔掉：重新打开显示器菜单再选 | 否 | SwitchDisplay、SetDisplayScale | D-13 |
| `SCALE_UNSUPPORTED` | 那块屏幕现在没有这一档缩放：重新打开显示器面板再选 | 否 | SetDisplayScale（分辨率刚变过，或那边改用了自定义缩放） | R-044 |
| `SCALE_FAILED` | 没能改缩放：对方的系统没有接受 | 是 | SetDisplayScale | R-044 |
| `UPDATE_DISABLED` | 这个安装包没开通自动更新：新版本先手动安装；装上开通了自动更新的安装包以后，这里才能一键更新 | 否 | CheckUpdate、ApplyUpdate（没有发布证书公钥的开发构建，或打包时没编进发布仓库令牌） | R-014 |
| `UPDATE_SIGNATURE` | 更新包的签名不对，为安全起见没有安装 | 否 | CheckUpdate、ApplyUpdate | R-014、单向门 U-8 |
| `UPDATE_DOWNGRADE` | 已经是最新版本 | 否 | ApplyUpdate（发布页上的版本不比本机新，含旧版本回放） | R-014、单向门 U-8 |
| `UPDATE_HASH` | 下载的安装包和发布的不一致，为安全起见没有安装；再试一次 | 是 | ApplyUpdate | R-014、单向门 U-8 |
| `UPDATE_FETCH` | 连不上发布页或下载中断，检查网络后再试 | 是 | CheckUpdate、ApplyUpdate | R-014 |
| `UNAVAILABLE` | 连不上那台电脑的Meridian Desk | 是 | 所有设备间请求 | — |
| `CODE_INVALID` | 连接码不对：请让对方重新复制一次 | 否 | 本机 ipc.Connect 带的连接码解不开 | R-036 |
| `DIRECT_PIN_WRONG` | PIN 不对，请向对方再确认一遍 | 是 | RequestControl（公网直连） | R-036 |
| `PIN_LOCKED` | PIN 输错太多次，对方的 PIN 已经换了，10 分钟后再试 | 稍后 | RequestControl（公网直连）：10 分钟内错了 5 次 | R-036 |
| `CERT_MISMATCH` | 对方的证书和连接码对不上：可能连错了电脑，或有人冒充 | 否 | 本机 ipc.Connect（公网直连）：TLS 握手时对方证书指纹和连接码里的不一样 | R-036 |
| `DIRECT_UNREACHABLE` | 连不上对方：对方没开公网直连，或者光猫、路由器挡住了；两边都要有公网 IPv6 | 是 | 本机 ipc.Connect（公网直连）：8 秒内连不上连接码里的地址 | R-036 |
| `NO_IPV6` | 这台电脑没有公网 IPv6 地址：光猫或路由器没开 IPv6，或运营商没给 | 是 | 本机 ipc.GetShares 的 direct.problem：开着公网直连但找不到公网 IPv6 固定地址 | R-036 |
| `DIRECT_ONE_WAY` | 公网直连时不能传文件，这台电脑复制的文字也同步不过去 | 否 | 被控端往控制端推剪贴板、发文件、放上文件，被控端要向控制端要文件（会话是公网直连的） | R-036 |
| `DIRECT_LISTEN_FAILED` | 公网直连的端口 47911 被别的程序占着 | 是 | 本机 ipc.GetShares 的 direct.problem：在公网地址上开入口失败 | R-036 |
| `HOST_LOCKED` | 对方锁屏了，或者还没登录：解锁后再传文件 | 解锁后 | ipc.DoFile、peer.DoFile：控制端这时只看得到锁屏画面，照做就等于绕过锁屏密码；传输列表里的自己等，解锁后接着传 | R-047 |
| `PATH_GONE` | 找不到这个文件或文件夹，可能被移走、删掉了：刷新一下再看 | 刷新后 | ipc.DoFile：路径不在了，或不是这台电脑上的绝对路径（网络路径也不行） | R-047 |
| `NO_ACCESS` | 没有权限打开，或者正被别的程序占着 | 处理后 | ipc.DoFile：登录那台电脑的用户自己也打不开的；Mac 还没允许访问桌面、文稿、下载 | R-047 |
| `DISK_FULL` | 磁盘空间不够：清理一下，或换个文件夹 | 腾出空间后 | ipc.DoFile：开始写之前按文件大小查，写到一半满了也回它 | R-047 |
| `BAD_NAME` | 这个名字不能用 | 否 | ipc.DoFile：名字是空的，或带 .. | R-047 |
| `NAME_TAKEN` | 已经有同名的文件，换个名字 | 换名后 | ipc.DoFile：新建文件夹时 | R-047 |
| `TRANSFER_LOST` | 传到一半对方的程序重启了：点「重试」从头再传 | 是 | ipc.DoFile：没见过的传输编号，或大小对不上；传输列表先自己从头试一次 | R-047 |
| `NETWORK_PATH` | 不能直接传网络位置里的文件：先复制到这台电脑上再传 | 否 | 粘贴、拖进来的文件在 `\\\\服务器\\共享` 上：去连陌生服务器会交出 Windows 登录凭据的散列，一律不碰 | R-047 |
| `SOURCE_CHANGED` | 文件在传的时候被改了：改完再点「重试」 | 是 | 传输列表自己发现的，不经过网络：读到的大小或修改时间和开始时不一样 | R-047 |
| `SAVE_FAILED` | 没存上，还是原来的样子：看看这台电脑的磁盘空间，再点一次 | 是 | 本机 ipc.SetAlwaysAllow：总是允许名单写不进硬盘 | R-006 第 3 条 |
| `INTERNAL` | 出了点问题，日志已记下；重试或重启Meridian Desk | 是 | 所有 | — |

## 状态标签

`ipc.Device.label` 的取值，和设备列表上显示的文字一一对应（驱动层 `Row.label`、术语表）。正常时标签为空，连接方式单独放在 `ipc.Device.link`（驱动层 `Row.connection`：“直连” / “中继”）。

| 取值 | 界面文字 | 能连接 |
|---|---|---|
| （空） | 正常，列表上显示连接方式：`Link.kind` 为 direct 时“直连 {延迟} 毫秒”，relay 时“中继 {延迟} 毫秒”；还不知道延迟（`latency_ms` 为 0，没“重新检测”过）时只写“直连”“中继” | 是 |
| `offline` | 离线（“几天前在线”放在第二行和检查器里；FileVault 的 Mac 在检查器加“需要本机解锁”说明） | 否 |
| `not_open` | 未开放控制 | 否 |
| `busy` | 正在被 {} 控制（{} 取 `Device.controlled_by`）；控制它的就是本机时写“控制中”（主界面按自己的会话判断） | 否 |
| `controlling_me` | 正在控制这台电脑 | 否（一台控制另一台时不能反过来） |
| `unreachable` | 连不上（组网里在线，但那台电脑的 Meridian Desk 没回应；检查器写怎么办） | 否，每 30 秒自动再试 |
| `waiting_login` | 等待本机登录 | 否 |
| `host_abnormal` | 推流服务异常 | 否（可远程重启） |
| `version_too_old` | 版本过旧，需升级到 ≥ {}（{} 取 `Device.min_app_version`；`Device.upgrade_self` 为真时检查器另写“本机需要升级”） | 否 |
| `missing_permission` | 缺少权限 | 否 |
| `unknown` | 状态未知 | 否。只在主界面里用，不经过网络：本机服务断开了，每台电脑（含本机行）都这样写，不再显示断开前的“直连”；恢复后自动换回来 |
| （本机行） | 不用标签，`Device.is_self` 为真，列表标“本机”，状态写可被控 / 缺少权限 / 未开放控制；正被控制时标签是 `busy`，写“正在被 {} 控制”，{} 带控制端电脑名 | 否 |

## 检查器说明

点开列表里一台电脑，检查器状态区在状态标签下面按情况加这几行（K-02；主界面 `DevicesModel`、验收驱动层 `_detail_lines` 都按这张表）。中继的几条处理步骤只在 `Link.kind` 为 relay 时按顺序列出，前面先放 `Link.reason`（tailscaled 说得出原因时）。

| 取值 | 界面文字 | 什么时候显示 |
|---|---|---|
| `last_seen` | {}前在线 | 离线：{} 是“3 天”“2 小时”“几分钟” |
| `filevault_offline` | 开了 FileVault 的 Mac 重启后需要本机解锁，解锁后会自动上线 | 离线、是 Mac、上次知道它开了 FileVault（R-011） |
| `unreachable_help` | 那台电脑开着，但它的 Meridian Desk 没有回应。常见原因：它的 Meridian Desk 没在运行；或者它是 Mac，同时开着官方 Tailscale，而 Meridian Desk 还没更新到最新版 | 连不上（`unreachable`） |
| `upgrade_self` | 本机需要升级：在设置里检查更新 | 版本过旧且要升级的是本机（D-14） |
| `upgrade_peer` | 那台电脑上的Meridian Desk需要升级：在那台电脑的设置里检查更新 | 版本过旧且要升级的是对方（D-14） |
| `host_abnormal_help` | 那台电脑的推流服务反复退出，已停止自动重启。点“远程重启服务”再试一次；还不行要到那台电脑前看看 | 推流服务异常（R-009） |
| `remote_restarted` | 已重启 | 点“远程重启服务”成功（R-009） |
| `renamed` | 已改名 | 检查器里改名成功（R-027） |
| `fallback_opened` | 已打开远程桌面：登录时输入那台电脑的系统账号密码 | 点“用兜底远程桌面连接”，调起了系统远程桌面或屏幕共享（R-010） |
| `fallback_need_windows_app` | 要先在这台 Mac 上装微软 Windows App，装好后再点一次：{} | 兜底：Mac 控制 Win 专业版，{} 是下载链接（R-010） |
| `fallback_vnc_opened` | 已打开屏幕共享窗口：输入那台 Mac 的账号密码登录 | 兜底：Win 控制 Mac，打开了内置 VNC 查看器（D-12，K-08b） |
| `vnc_unreachable` | 连不上这台 Mac 的屏幕共享：确认它在线，并且在「系统设置 → 通用 → 共享」里打开了「屏幕共享」 | 内置 VNC 查看器：连不上 5900（K-08b） |
| `vnc_bad_login` | 账号或密码不对：输入这台 Mac 的登录账号（用户名）和开机密码 | 内置 VNC 查看器：Mac 拒绝了账号密码 |
| `vnc_no_ard` | 这台 Mac 的屏幕共享不接受账号密码登录：在「屏幕共享」的设置里允许这台 Mac 的用户访问 | 内置 VNC 查看器：对方不提供 Apple 远程桌面认证（安全类型 30） |
| `vnc_closed` | 屏幕共享断开了：那台 Mac 可能睡眠、断网，或有人关了屏幕共享 | 内置 VNC 查看器：连上后对方断开 |
| `fallback_confirm_win` | 开启后，你自己的其他电脑能用系统远程桌面连到这台电脑，连的时候要输入这台电脑的系统账号密码，账号没设密码就连不上。分享给别人的不能用 | 设置页打开「兜底远程桌面」前的确认（Win，R-010 安全基线） |
| `fallback_confirm_mac` | 开启后，你自己的其他电脑能用屏幕共享连到这台电脑，连的时候要输入这台电脑的系统账号密码。分享给别人的不能用。还要在“系统设置 → 通用 → 共享”里打开“屏幕共享” | 同上（Mac） |
| `relay_step_firewall` | 两边的防火墙都要放行 UDP 41641：Meridian Desk已在本机加了规则，路由器或公司防火墙可能还挡着 | 中继（R-008） |
| `relay_step_nat` | 路由器打开 UPnP 或 NAT-PMP，或者让两边都用上 IPv6，直连更容易打通 | 中继 |
| `relay_step_network` | 公司、学校、酒店的网络常常只能走中继：换个网络（比如手机热点）后点“重新检测” | 中继 |

## 串流窗口

控制别的电脑时，串流窗口上方工具条和它弹出的面板里的文字（R-007、D-13，K-04）。

| 取值 | 界面文字 | 什么时候显示 |
|---|---|---|
| `ended_by_me` | 你断开了连接 | 点工具条上的“断开”或关掉串流窗口之后 |
| `clip_syncing` | 剪贴板同步中 | 工具条上，会话中一直显示：两边复制的文字会自动同步 |
| `quality_max` | 码率最高 {} 兆比特每秒 | 画质面板的码率滑块左边；{} 是选的码率，自动码率在它下面调（R-045） |
| `quality_hint` | 默认值在本机设置里改。网络慢时会自动降低，不用手动调 | 画质面板底部，写着现在的码率（`rate_auto`）时（R-045） |
| `quality_hint_fixed` | 默认值在本机设置里改。网络慢时调低码率，字会稍微糊一点 | 画质面板底部，对方不能边推边改码率时（0.1.50 之前的版本） |
| `quality_applying` | 正在按新画质重新连接… | 改了画质，串流窗口断开再开流时 |
| `scale_title` | 显示缩放 | 显示器面板里，对方那块屏幕能改缩放时（R-044） |
| `scale_recommended` | {}（推荐） | 系统推荐的那一档；Mac 写“{}（默认）” |
| `scale_hint` | 改的是对方电脑，断开后自动改回去 | 「显示缩放」下面 |
| `scale_changed` | 缩放已改成{} | 改成之后；{} 是那一档 |
| `rate_auto` | 现在 {} 兆比特每秒，随线路自动调 | 画质面板的码率下面，被控端支持自动码率时（R-045） |
| `display_switched` | 已切到{} | 在显示器菜单里选了另一块之后；{} 是显示器名 |

## 分享管理

分享管理页和后台模式的允许弹窗上的文字（R-006，K-06）。`how_*` 是“最近谁连过”的“怎么进来的”一列（history.jsonl 的 how）。

| 取值 | 界面文字 | 什么时候显示 |
|---|---|---|
| `how_own` | 本人的电脑 | 连接记录：同一个组网账号的电脑 |
| `how_always` | 总是允许 | 连接记录：勾过“总是允许此人”，没弹窗就进来了 |
| `how_asked` | 你点了允许 | 连接记录：电脑前的人在允许弹窗上点了允许 |
| `how_phone` | 已配对的 iPhone | 连接记录：本机主人用 PIN 配对过的 iPhone |
| `ask_title` | {} 想控制这台电脑 | 允许弹窗标题（原型 `.ask`）；{} 是请求者显示名 |
| `ask_from` | {1}（{2}）用「{3}」，通过你的分享发来请求。允许后对方能看到屏幕、用键盘鼠标，你随时能断开。 | 允许弹窗正文；{1} 显示名，{2} 登录名（显示名谁都能改，登录名冒充不了），{3} 对方电脑名 |
| `ask_always` | 总是允许此人（以后不再问，你不在也能连） | 允许弹窗的勾选框 |
| `ask_left` | {} 秒内没人点会自动拒绝 | 允许弹窗倒计时 |
| `ask_queue` | 还有 {1} 个请求在排队：{2} | 允许弹窗：队列里不止一个；{2} 是下一个人 |
| `share_empty` | 这台电脑还没分享给任何人 | 分享管理页，没有被分享人时 |
| `share_accepted` | 已接受分享，能请求控制这台电脑 | 分享管理页，每个被分享人的第二行 |
| `share_revoke_confirm` | 收回要在 Tailscale 后台确认，点下面的按钮会打开那一页。收回后 10 秒内：{} 的列表里这台电脑消失；正在进行的控制会断开；“总是允许”一并清除 | 点“收回分享”的确认框；{} 是被分享人 |
| `history_empty` | 还没有人连过这台电脑 | 分享管理页“最近谁连过”为空时 |

## 发送浮窗

被控时拖文件发给控制端（R-031）：被控端发送浮窗和控制端收到提示上的文字。出错时浮窗显示错误码的文字。

| 取值 | 界面文字 | 什么时候显示 |
|---|---|---|
| `hint` | 拖文件到这里，发给 {} | 被控端：会话中浮窗的平时样子，{} 是控制者显示名 |
| `sending` | 正在发送 {} | 被控端：正在发的文件名 |
| `sent` | 已发送 | 被控端：一个文件发完 |
| `folder` | 文件夹发不了，请先压缩成一个文件 | 被控端：拖进来的是文件夹 |
| `received` | 收到 {} | 控制端：串流画面右下角，{} 是文件名；按钮“打开文件夹” |

## 文件传输

串流工具条上的文件传输（R-035）：控制端工具条面板和被控端发送浮窗里“对方放上来的文件”的文字。出错时显示错误码的文字。

| 取值 | 界面文字 | 什么时候显示 |
|---|---|---|
| `button` | 文件传输 | 控制端：工具条按钮；放了文件时后面带个数 |
| `empty` | 把文件拖到这里，或按 Ctrl+V 粘贴，对方就能下载 | 控制端：面板里还没有文件 |
| `offered` | 已放上 | 控制端：放上去的清单对方收到了 |
| `remove` | 移除 | 控制端：每个文件后面的按钮 |
| `cleared` | 断开后列表会清空，文件还在你电脑原处 | 控制端：面板底部的说明 |
| `old_peer` | 对方要升级才能下载 | 控制端：对方是不支持的旧版本（VERSION_TOO_OLD） |
| `where` | 在远程画面右侧的「发送文件」浮窗里点「下载」，存进那台电脑的「下载」；你自己点、对方点都行 | 控制端：面板标题下的说明，告诉人文件去了哪里 |
| `wait` | 等对方下载 | 控制端：文件大小后面，对方还没下过 |
| `peer_downloading` | 对方正在下载 {}% | 控制端：文件大小后面，{} 是进度 |
| `peer_done` | 对方已下载 | 控制端：文件大小后面，对方下完过一次（绿色） |
| `take_title` | 从对方拿文件 | 控制端：面板下半截的标题 |
| `take_how` | 在远程画面里选中对方的文件按 Ctrl+C，就会列在这里，点「下载」存进你的「下载」 | 控制端：下半截的说明（被控端的发送浮窗不进推流画面，控制者看不到，不能教人往那里拖） |
| `host_copied` | {} 可以下载你复制的 {} 个文件 | 被控端：发送浮窗里，会话中本机复制了文件时（R-035 反方向）；第一个 {} 是控制者，第二个是个数 |
| `open_folder` | 打开文件夹 | 控制端：这次收到的每个文件后面的按钮 |
| `shared_title` | 对方放上来的文件 | 被控端：发送浮窗里清单的标题 |
| `download` | 下载 | 被控端：每个文件后面的按钮；控制端：“从对方拿文件”里对方复制的每个文件后面 |
| `downloading` | 正在下载，{}% | 两端：正在下的那个文件下面，{} 是进度 |
| `saved` | 已存进「下载」 | 两端：一个文件下完；按钮“打开文件夹” |
| `old_peer_take` | 对方要升级才能从它那里拿文件 | 控制端：被控端版本不支持反方向（FetchFile 回 VERSION_TOO_OLD） |
