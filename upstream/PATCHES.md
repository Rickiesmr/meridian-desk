# 上游补丁登记

规范见 `docs/standards/upstream.md`。`tools/check/upstream_patches.py` 按「基线」表找出基线之后我们加的提交，没登记在这里的会让检查失败。

## 基线

| 名字 | 标签 | 上游仓库 |
|---|---|---|
| tailscale | `v1.106.4` | https://github.com/tailscale/tailscale |
| sunshine | `v2026.914.233613` | https://github.com/SunshineStream/Sunshine |
| moonlight-qt | `v6.2.0` | https://github.com/moonlight-stream/moonlight-qt |
| libvncserver | `LibVNCServer-0.9.15` | https://github.com/LibVNC/libvncserver |

libvncserver（2026-12-09 加，K-08b 内置 VNC 查看器只用其中的 libvncclient，Win 版静态链接；GPL-2.0+）没有补丁，子模块直接指官方仓库的基线标签。

骨架阶段子模块直接指向官方仓库的基线标签。第一次需要改上游时，再在 GitHub 上建分叉（`onedesk` 分支），把子模块地址换成分叉，并在这里登记。

**分叉放在哪（2026-12-09 用户定）**：GitHub 对公开仓库的“派生”只能是公开的，而主仓库是私有的，所以不用派生，在用户账号下建了三个私有仓库，存“上游基线标签 + `onedesk` 分支”：

| 名字 | 我们的仓库 | 子模块现在指向 |
|---|---|---|
| sunshine | https://github.com/Rickiesmr/meridian-desk-sunshine | 我们的仓库，`onedesk` 分支 |
| moonlight-qt | https://github.com/Rickiesmr/meridian-desk-moonlight-qt | 我们的仓库，`onedesk` 分支 |
| tailscale | https://github.com/Rickiesmr/meridian-desk-tailscale | 我们的仓库，`onedesk` 分支（2026-12-11 起，第一个补丁 prefer-public-ipv6）。CI 配了 `UPSTREAM_READ_TOKEN`（能读这个私有仓库的令牌，用户来建）就直接拉；没配时拉官方基线标签再打 `upstream/patches/tailscale/` 的补丁，代码相同（`.github/workflows/ci.yml`） |

子模块指针已指向我们仓库里打了补丁的提交。补丁同时用 `git format-patch` 导出到 `upstream/patches/<名字>/`，主仓库里留一份可读的副本。
换电脑：`git submodule update --init upstream/<名字>`（要有私有仓库的读权限）。

## 补丁

| 组件 | 提交 | 标题 | 为什么（需求 / ADR） | 能否随上游丢弃 |
|---|---|---|---|---|
| sunshine | `onedesk: host-authorize-hook 推流授权挂钩接组网服务（hostctl）`（`upstream/patches/sunshine/0001-host-authorize-hook.patch`） | TLS 校验和开流改问组网服务；推流服务端身份由组网服务下发、不落盘；kick / 指令流断开断开会话；会话结束回报；不开网页管理界面。逻辑在 `src/host/` | 单向门 U-2、U-4、U-11；第 4 步 F1、F2；实验 E5、E10 | 否（依赖我们的组网服务） |
| moonlight-qt | `onedesk: client-skip-pin 开流请求带上一次性放行码`（`upstream/patches/moonlight-qt/0001-client-skip-pin.patch`） | 开流请求带 `onedesk_grant`；地址和服务端证书由主界面用组网服务给的，不做 PIN 配对（那部分在 `src/ui/`） | R-005、D-08；实验 E5 | 否（依赖我们的组网服务） |
| moonlight-qt | `onedesk: ui-home 首页换成设备页、--agent 后台模式`（`upstream/patches/moonlight-qt/0002-ui-home.patch`） | `app.pro` 在 `ONEDESK_UI_PRI` 有值时挂上主仓库 `src/ui/onedesk.pri`；`main.cpp` 注册我们的 QML 类型、首页换成设备页、带 `--agent` 时只跑后台模式（提示条）。界面和视图模型都在 `src/ui/`、`src/app/` | R-002、R-005、R-012；ADR 0001 D-S2-5 | 否（依赖我们的组网服务） |
| moonlight-qt | `onedesk: own-settings 设置和缓存放自己的目录、存成 INI 文件`（`upstream/patches/moonlight-qt/0003-own-settings.patch`） | `main.cpp` 组织名、应用名改成 onedesk，`QSettings` 默认存 INI（Win 在 `%APPDATA%\onedesk\onedesk.ini`）：不和同一台电脑上的官方 Moonlight 共用注册表，画质默认值（1080p60）和客户端证书各管各的 | R-007；design.md 3c | 否（我们的默认画质依赖它） |
| sunshine | `onedesk: host-switch-display 回报显示器、按组网服务切显示器`（`upstream/patches/sunshine/0002-host-switch-display.patch`） | `main.cpp` 给 `src/host` 一个列显示器的回调（`platf::display_names` 的顺序配 libdisplaydevice 的分辨率、主显示器；有会话时不列）、切显示器回调走自带的 `mail::switch_display`；`nvhttp.cpp` 开流放行时按 `display_index` 选显示器；`video.cpp` 采集线程启动时先取已指定的显示器。回报和编号换算在 `src/host/` | R-007、D-13；K-04 | 否（依赖我们的组网服务） |
| sunshine | `onedesk: host-pin-hook iPhone PIN 配对先问组网服务、主人输的 PIN 转给 nvhttp::pin`（`upstream/patches/sunshine/0003-host-pin-hook.patch`） | `nvhttp.cpp` 配对请求登记好后调 `onedesk::host::pin_requested`，组网服务 WhoIs 不是本机主人就 `cancel_pairing`；加 `onedesk_pairing_client` 在 `pin` 之前取这次配对的客户端证书指纹和设备名；`main.cpp` 的 `submit_pin` 另开线程调 `nvhttp::pin`，完成或放弃后 `pairing_finished` | R-019、K-11（design.md「K-11 设计补充」第 5 条） | 否（依赖我们的组网服务） |
| moonlight-qt | `onedesk: main-window 普通启动载入一体远控自己的主窗口`（`upstream/patches/moonlight-qt/0004-main-window.patch`） | `main.cpp` 普通启动时先 `prepareMainWindow`（Windows 11 打开窗口透明底），载入 `onedesk::ui::mainWindow()`（主仓库 `src/ui/MainWindow.qml`：标题、侧栏 + 设备页），载入后 `decorateMainWindow` 打开 Mica 材质和深色标题栏；命令行串流、配对仍用 moonlight 的 `main.qml`。实现都在 `src/app/onedeskui.cpp` | R-002；K-13 主界面对齐原型 | 否（依赖我们的界面） |
| moonlight-qt | `onedesk: stream-segue 串流等待页自带黑底白字`（`upstream/patches/moonlight-qt/0005-stream-segue.patch`） | `StreamSegue.qml` 自己铺黑底、字写死白色：我们的主窗口是浅色或材质透明底，原版靠深色主窗口衬白字 | R-005；2026-12-11 用户反馈 | 否（我们的主窗口是浅色） |
| moonlight-qt | `onedesk: show-cursor 远程桌面鼠标模式下默认显示本机光标`（`upstream/patches/moonlight-qt/0006-show-cursor.patch`） | `input.cpp` 绝对鼠标时默认显示本机光标（被控电脑没接鼠标时 Windows 不画光标）；我们固定用绝对鼠标（`src/app/session/sessionmodel.cpp`） | R-007；2026-12-11 用户反馈 | 能（上游若加同样的选项）。2026-12-12 起默认值被 0012 cursor-in-video 改回藏起 |
| moonlight-qt | `onedesk: stream-loading 画面出来前显示一体远控自己的等待页`（`upstream/patches/moonlight-qt/0007-stream-loading.patch`） | `StreamSegue.qml` 记下原文阶段名，载入主仓库 `src/ui/session/StreamLoading.qml` 画中文进度，原版转圈和提示不显示 | R-005；2026-12-11 用户要求 | 否（依赖我们的界面） |
| moonlight-qt | `onedesk: window-action 工具条切全屏 / 窗口、最小化串流窗口`（`upstream/patches/moonlight-qt/0008-window-action.patch`） | `Session::requestWindowAction` 推 SDL 用户事件 106，事件循环里最小化（`SDL_MinimizeWindow`）、最小化时还原、否则 `toggleFullscreen`；串流工具条（`src/ui/session/StreamToolbar.qml`）经 `SessionModel.toggleWindowed / minimizeStream` 调它，远控时不断开就能回到本机 | R-007；2026-12-11 用户反馈 | 能（上游若加同样的接口） |
| moonlight-qt | `onedesk: stream-brand 串流窗口标题和图标换成 Meridian Desk`（`upstream/patches/moonlight-qt/0009-stream-brand.patch`） | `session.cpp` 串流窗口标题“电脑名 - Meridian Desk”，图标用主仓库 `src/ui/meridian.svg`（没编进我们的界面时仍用原版图标） | 002 品牌；2026-12-11 用户要求 | 否（品牌） |
| moonlight-qt | `onedesk: single-window 主窗口每个用户只开一个`（`upstream/patches/moonlight-qt/0010-single-window.patch`） | `main.cpp` 加载主窗口前调 `onedesk::ui::claimMainWindow`，已开着就退出；锁文件和本机套接字在 `src/app/singlewindow.cpp` | R-028；2026-12-11 用户反馈 | 否（依赖我们的界面） |
| moonlight-qt | `onedesk: agent-back 主窗口启动时把退出过的后台模式拉回来`（`upstream/patches/moonlight-qt/0011-agent-back.patch`） | `main.cpp` 普通启动拿到主窗口后调 `onedesk::ui::ensureAgentRunning`（`src/app/singlewindow.cpp`） | R-033；2026-12-11 托盘菜单退出 | 否（依赖我们的界面） |
| moonlight-qt | `onedesk: cursor-in-video 光标在画面里时只显示对面的，移出画面再显示本机的`（`upstream/patches/moonlight-qt/0012-cursor-in-video.patch`） | `input.cpp` 绝对鼠标时默认也藏本机光标；出了画面（黑边、我们的工具条窗口）显示本机光标，`mouse.cpp` 原有的进出画面切换。取代 0006 show-cursor 的默认显示 | R-007；2026-12-12 用户问“为什么远程的时候会显示两个鼠标”，选“光标在画面里时只显示对面的”。代价：被控电脑没接鼠标时画面里看不到光标，Ctrl+Alt+Shift+C 显示本机光标 | 否（我们的取舍） |
| moonlight-qt | `onedesk: local-cursor 被控端不画光标时一直显示本机光标`（`upstream/patches/moonlight-qt/0013-local-cursor.patch`） | `StreamingPreferences` 加不存盘的 `onedeskLocalCursor`；`input.cpp` 它为真时绝对鼠标下一直显示本机光标。我们的会话模型连 Mac 时设为真（0.1.41 起连 0.1.41 及以后的 Windows 也设，见 0019） | R-007、需求 003；2026-12-12 用户 Win 控制 Mac：“在 Mac 上看很流畅，看控制界面鼠标有延迟” | 否（依赖我们的会话模型） |
| moonlight-qt | `onedesk: mac-threaded-render Mac 上用 Qt 默认的多线程渲染，界面动画不掉帧`（`upstream/patches/moonlight-qt/0014-mac-threaded-render.patch`） | `main.cpp` 在 Mac 上不再把 `QSG_RENDER_LOOP` 设成 basic | 需求 003；2026-12-12 用户“Mac 上动态效果卡卡的”，同一台 M1 实测 basic 每 3 秒掉 8～11 帧、threaded 1～4 帧 | 能（上游 f57257cb 曾改成默认渲染，因 Linux Qt5 问题撤回） |
| moonlight-qt | `onedesk: swap-ctrl-cmd 一边是 Mac 一边是 PC 时对调 Ctrl 和 Win/Command，复制粘贴按各自习惯的键`（`upstream/patches/moonlight-qt/0015-swap-ctrl-cmd.patch`） | `keyboard.cpp` 按 `onedeskSwapCtrlMeta` 对调 Ctrl 和 Win 键及修饰位；Mac 控制端不抓系统键时也发 Command | 需求 003；2026-12-12 用户 Win 控制 Mac“无法使用复制粘贴快捷键” | 能（上游没有这个选项） |
| moonlight-qt | `onedesk: loading-animate 等待页动画按自己的开关跑，不再读被藏起来的转圈的 visible`（`upstream/patches/moonlight-qt/0016-loading-animate.patch`） | `StreamSegue.qml` 加 `onedeskAnimate`，初始化完设真、接通设假 | 2026-12-12 用户截图连接等待页不动：“这里做成动态效果” | 能（只动我们加的等待页） |
| moonlight-qt | `onedesk: caps-switch-input 控制 Mac 时 Caps Lock 发 Control+空格切换 Mac 的输入法`（`upstream/patches/moonlight-qt/0017-caps-switch-input.patch`） | `keyboard.cpp` 按 `onedeskCapsSwitchesInput` 把 Caps Lock 换成 Control+空格；Win 控制端松开后把本机大写锁定拨回去 | 2026-12-12 用户“只有控制 mac 时用 Caps Lock 切换语言” | 能（上游没有这个选项） |
| moonlight-qt | `meridiandesk: rename 内部代号从 onedesk 改成 meridiandesk`（`upstream/patches/moonlight-qt/0018-rename.patch`） | 标记、`streamingpreferences.h` 的字段、编译开关、命名空间改成新代号；`main.cpp` 设组织名、应用名为 `meridiandesk`，并在第一次读设置前调 `meridiandesk::ui::adoptLegacyNames()` 抄 0.1.33 及以前的旧设置（主仓库 specs/004 R-406） |
| moonlight-qt | `meridiandesk: launch-local-cursor 显示本机指针时开流请求请被控端别画指针`（`upstream/patches/moonlight-qt/0019-launch-local-cursor.patch`） | `nvhttp.cpp` 在 `meridiandeskLocalCursor` 为真时开流 URL 带 `meridiandesk_cursor=local`；主仓库会话模型连 Mac 或 0.1.41 起的 Windows 时设它 | 2026-12-13 同上 | 否（依赖推流进程补丁 0010） |
| moonlight-qt | `meridiandesk: mac-send-cmd Mac 控制端一律发 Command，Mac 控制 Mac 时 Command+C/V 不再变成字母`（`upstream/patches/moonlight-qt/0020-mac-send-cmd.patch`） | `keyboard.cpp` 在 Mac 上 `sendGui` 恒为真：控制 PC 时照旧按 swap-ctrl-cmd 换成 Ctrl，控制 Mac 时原样发 Command | 需求 003；2026-12-14 用户 Mac 控制 Mac：Command 被丢掉，Command+C/V 到对面变成字母 | 能（上游 Mac 端不抓系统键时不发 Command） |
| moonlight-qt | `meridiandesk: fast-start 不再弹远程桌面鼠标提示，开流不等提示淡出，连接页少等 3.5 秒`（`upstream/patches/moonlight-qt/0021-fast-start.patch`） | `session.cpp` 在 `MERIDIANDESK_UI` 下不发“远程桌面鼠标可能影响游戏”提示；`StreamSegue.qml` 有提示时也不推迟 `session.start()` | 2026-12-14 用户：连接页加载太久；被控端日志里控制端每次在开流前空等约 5 秒，其中 3.5 秒是这条提示的显示加淡出 | 能（上游给游戏用，提示有意义） |
| sunshine | `onedesk: rtsp-launch-window 开流后至少等 30 秒完成 RTSP 握手`（`upstream/patches/sunshine/0004-rtsp-launch-window.patch`） | `rtsp.cpp` 的 `session_raise`：开流请求登记后等 RTSP 握手的时间取 `max(ping_timeout, 30 秒)`；断线检测仍按 `ping_timeout`（10 秒） | R-008、R-005；2026-12-11 用户实测走中继（往返 0.53 秒）时开流报 RTSP PLAY 失败 10054 | 能（上游若放宽这个时间） |
| sunshine | `onedesk: mac-appdata 推流进程在 Mac 上用自己的数据目录，不和另装的 Sunshine 共用 ~/.config/sunshine`（`upstream/patches/sunshine/0005-mac-appdata.patch`） | `src/platform/macos/misc.mm` 的 `appdata()` 在编进组网服务挂钩（`ONEDESK_HOST`）时返回 `~/Library/Application Support/Meridian Desk/host` | 需求 003 R-041；2026-12-12 用户的 Mac 另装着 Homebrew 的 Sunshine，两边写进同一个目录 | 否（只对我们的构建） |
| sunshine | `onedesk: mac-no-cursor 推流进程在 Mac 上截屏不带光标，控制端显示本机光标`（`upstream/patches/sunshine/0006-mac-no-cursor.patch`） | `src/platform/macos/av_video.m` 编进我们的推流进程（`ONEDESK_HOST`）时 `AVCaptureScreenInput.capturesCursor = NO` | 需求 003；2026-12-12 画进画面的光标要等截屏、编码、网络、解码，Mac 截屏又慢，控制端看光标明显滞后 | 否（依赖控制端显示本机光标，moonlight 补丁 0013） |
| sunshine | `meridiandesk: rename 内部代号从 onedesk 改成 meridiandesk`（`upstream/patches/sunshine/0007-rename.patch`） | 标记、编译开关 `MERIDIANDESK_HOST`、挂钩用的 cmake 变量 `MERIDIANDESK_HOST_CMAKE` 改成新代号（主仓库 specs/004）；推流行为不变 |
| sunshine | `meridiandesk: capture-reinit-reason 记下每次重建采集的原因`（`upstream/patches/sunshine/0008-capture-reinit-reason.patch`） | `display_base.cpp` 在 AcquireNextFrame 返回 ACCESS_LOST/DENIED/WAIT_ABANDONED、ReleaseFrame ACCESS_LOST、DXGI 工厂过期时各记一行；`video.cpp` 切显示器和每次重建开始时记一行。只加日志，不改行为 | 2026-12-13 用户被控电脑会话中每 5 秒重建一次采集和编码器，原因不明 | 能（纯日志） |
| sunshine | `meridiandesk: capture-fast-recover 桌面复制被收回时原地重连，不拆编码器`（`upstream/patches/sunshine/0009-capture-fast-recover.patch`） | `duplication_t::reduplicate_in_place`：AcquireNextFrame / ReleaseFrame 报 ACCESS_LOST 时在同一块屏幕、同一个 D3D 设备上重新复制，尺寸、方向、刷新率和 init() 时一样就返回 timeout 接着采；复制失败、模式变了、1 秒内连丢三次照旧整套重建 | 2026-12-13 用户被控电脑上另一个常驻程序每 5 秒让桌面复制报 ACCESS_LOST（0.1.39 日志），每次整套重建卡 0.3～0.4 秒 | 能（上游若改成原地重连） |
| sunshine | `meridiandesk: host-local-cursor 控制端显示本机指针时画面里不画被控端的指针`（`upstream/patches/sunshine/0010-host-local-cursor.patch`） | `nvhttp.cpp` 开流放行时按请求里的 `meridiandesk_cursor=local` 关掉 `display_cursor`，每次开流重设；没带的（旧版控制端、iPhone）照旧画进画面，并记一行 `meridiandesk: cursor in video on/off` | 2026-12-13 用户 Win 控制 Win 拖动时指针跟着画面一顿一顿，选“改成本机指针” | 否（依赖控制端补丁 0019） |
| sunshine | `meridiandesk: mac-sck-capture Mac 上用 ScreenCaptureKit 截屏，跳过防窥画面`（`upstream/patches/sunshine/0011-mac-sck-capture.patch`） | `av_video.m` 在 `MERIDIANDESK_HOST` 时用 ScreenCaptureKit 截屏，过滤掉本程序标题以 `meridiandesk-hide:` 开头的窗口（防窥画面、提示条），每秒重读窗口列表；起不来退回 AVCaptureScreenInput；`display.mm` 系统停掉截屏时返回 reinit。链接 ScreenCaptureKit 在主仓库 `src/host/meridiandesk_host.cmake` | 2026-12-14 用户：“控制 mac 防窥模式没有开”（Mac 截屏不认 NSWindowSharingNone，之前 Mac 不显示防窥） | 否（依赖我们的防窥窗口和窗口标题约定） |
| sunshine | `meridiandesk: prime-encoder-probe 启动时探到硬件编码器就记下显卡状态，被控端开机后第一次连接不再重测编码器`（`upstream/patches/sunshine/0012-prime-encoder-probe.patch`） | `video.cpp` 的 `probe_encoders` 第一次探到硬件编码器时调一次 `platf::needs_encoder_reenumeration()`，记下 DXGI 状态；探到的是软件编码就不记，第一次会话照旧重测 | 2026-12-14 用户：连接页加载太久；Rickie 被控端日志每次开机后第一次连接都 “Encoder reenumeration is required”，重测 3～6 秒 | 能（上游有意在第一次会话重测，防开机时显卡没就绪；我们只在已探到硬件编码器时跳过） |
| sunshine | `meridiandesk: idr-tracker 按帧号核对关键帧请求，编码器真漏了才再要一次`（`upstream/patches/sunshine/0013-idr-tracker.patch`） | 新 `src/idr_tracker.h`：记下第一个还没回应的关键帧请求的帧号，按出包的 pts 核对；那一帧的包不是关键帧或那一帧被丢才算漏，`avcodec_encode_session_t::request_normal_frame` 下一帧再带一次标记；单元测试 `tests/unit/test_idr_tracker.cpp` | 2026-12-14 用户：Mac 控制 Mac 卡卡的、优化编码器反复报错；M1 日志一次会话 14 条 “Encoder did not produce IDR frame when requested!”，实测是晚出一帧的误报 | 能 |
| sunshine | `meridiandesk: quiet-encoder-logs 探测和串流时不再反复报无害的错`（`upstream/patches/sunshine/0014-quiet-encoder-logs.patch`） | NVENC 只注销登记过的异步事件（`async_event_registered`），“不支持 YUV444”改 info；Windows 截屏 DRM 警告每次截屏一次；`get_mac_address` 找不到时每个地址只警告一次（Windows、Mac） | 2026-12-14 同上，Rickie 一天日志：DRM 警告 315 条、两条 NVENC 探测错误各 20 条、MAC 地址 22 条 | 能 |
| tailscale | `onedesk: prefer-public-ipv6 已通的公网 IPv6 直连排在 IPv4 和非公网 IPv6 前面`（`upstream/patches/tailscale/0001-prefer-public-ipv6.patch`） | `wgengine/magicsock/endpoint.go` 的 `betterAddr`：两条都已 ping 通时，公网 IPv6 胜过 IPv4（含局域网地址）和非公网 IPv6，不比延迟；本机回环不参与 | R-008；2026-12-11 用户要求“优先 IPv6 公网”（IPv4 常走全隧道 VPN、运营商 NAT） | 否（我们的取舍，和上游按延迟选相反） |
| tailscale | `onedesk: repunch-port 引擎可以换首选本地端口，之后的重新配置不改回去`（`upstream/patches/tailscale/0002-repunch-port.patch`） | `wgengine/userspace.go` 加 `SetListenPort`：改 `confListenPort` 再让 magicsock 换端口；原来每次重新配置都会把端口改回 41641。组网服务在某台电脑长时间中继时调它（`src/svc/node/repunch.go`） | R-008；2026-12-11 Rickie 到 23 楼一直中继，查到是路由器的连接记录卡死，换端口就是新连接；用户同意加 | 否（上游没有运行中换端口的接口） |
| tailscale | `onedesk: repunch-restun 换端口后立刻重新公布直连地址`（`upstream/patches/tailscale/0003-repunch-restun.patch`） | `SetListenPort` 末尾调 `ReSTUN`：只换端口不重新探测时，别的电脑要等下一次定时探测（最长约 26 秒）才知道新端口 | 同上 | 否（同上） |
| tailscale | `meridiandesk: fake-ip-fallback 本机开着代理 TUN（Clash Verge 等 fake-ip）时不用 198.18.0.0/15 的假地址，改走 DERP 兜底 DNS`（`upstream/patches/tailscale/0004-fake-ip-fallback.patch`） | `net/dnscache` 查到的地址落在 198.18.0.0/15（RFC 2544 测试段，Clash/mihomo、Clash Verge、Surge、sing-box 的 fake-ip）且本机有网卡拿着这个段的地址（代理软件的 TUN）时丢掉；全是假的就走已有的 `LookupIPFallback`（经 DERP 按 IP 问真实地址）。路由器上的 OpenClash 发的假地址不动：发到路由器它认得 | 2026-12-14 用户：Mac 要开着 Clash Verge 的 TUN。Mac 上组网的套接字绑在物理网卡（netns），拿到假地址从物理网卡发出去没人认，登录页会卡在“正在准备登录页…” | 能（假地址段是约定俗成，不是标准；上游可能想做成开关） |
