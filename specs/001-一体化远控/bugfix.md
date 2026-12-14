---
group: 实测
title: Windows 安装后连不上本机服务
summary: 记录 0.1.0 换机安装反馈、已确认的现象与复现所需证据。
---

## 现象

换机安装 0.1.0 后主界面能打开，设备页持续显示「连不上本机的一体远控服务，正在重试」。2026-12-10 用户回报 `onedesk` 为 `Stopped / Automatic`，服务状态列表没有 `Tailscale`。`svc.log` 显示服务启动约 6 秒后因 `router.New: unsupported OS "windows"` 退出。

## 根因和修复

- 上游 `tailscaled` 通过 `condregister` 导入 `osrouter` 并注册平台路由。内嵌系统网卡入口遗漏 `osrouter`，导致 `router.New` 找不到注册项。服务在监听本机命名管道前退出。
- 在 `src/svc/net/tsnode` 导入 `osrouter`，复用 Windows 和 macOS 路由实现。未修改上游。加入不需要管理员权限或系统网卡的回归测试，修复前确认失败，修复后在 Windows 通过。

## 复现与验证

1. 在 `src/svc` 运行 `go test ./net/tsnode -run '^TestPlatformRouterRegistered$' -count=1`，核对平台路由实现已注册。
2. 在原测试机运行 0.1.1 MSI 覆盖升级，等安装完成后打开主界面。确认 `Get-Service onedesk` 显示 `Running`，界面进入首次登录向导或设备列表。
3. 对照 `C:\ProgramData\onedesk\logs\svc.log`，确认 version 为 `0.1.1`，且新一轮启动未因 `router.New` 退出。原测试机验收待执行。

## 2026-12-14 文件传输面板点别处收不回

### 现象

用户在串流工具条点开「文件传输」后，点串流画面或别的程序，面板不收，只有点「收起」才收得回（截图：DESKTOP 控制 Rickie，窗口模式）。画质面板平时点别处能收。

### 根因

- 面板靠“工具条小窗失去激活”收起（`StreamToolbar.qml` 的 `onActiveChanged`）。小窗要先激活过，才会有“失去激活”。
- 有几条路会让面板开着、小窗却从没激活：
  - 从资源管理器把文件拖到面板上松手：接住的是面板里那块放置区（`FileShelfPanel.qml`），它不请求激活；工具条外层放置区的 `requestActivate` 这时不会被调到。
  - 拖着文件经过工具条又拖走：面板展开了，没松手，也没激活。
  - Windows 不让后台进程抢前台时，`requestActivate` 被拒。
- 这几种情况下点别处，没有任何事件，面板就一直开着。别的程序里的点击我们看不到。

### 修法

- 面板放置区松手后也请求激活（`FileShelfPanel.qml`）。
- 兜底：面板开着、小窗没激活时，鼠标（或拖着的文件）离开工具条约 1.5 秒还没回来就收（`StreamToolbar.qml` 的 `away` 计时器；面板刚展开、鼠标离开、拖着的文件离开时开始计时，到点再看一次“没激活、鼠标不在上面、没有拖着文件停在上面”）。正常激活过的情况不变：点别处立刻收。

### 复现与验证

- `python tools/dev/toolbar_away_repro.py`：用 qml 运行器打开真的 StreamToolbar，把请求激活换成空函数造出“激活被拒”，再测“点到别的窗口”。修改前“激活被拒”那条没过（5 秒时面板还开着），修改后两条都过、打印 PASS。
- 用户截图那次的具体路径没在真机上复现（开发机上 Windows 每次都给了激活）；装上带这个修复的版本后，请在真机上按截图那样再点一次。

## 2026-12-14 推流日志反复报编码器错误；Mac 被控丢包后卡顿

### 现象

- 用户：Mac 控制 Mac 感觉卡卡的；要求把编码器反复报错的问题一起优化，包括 Windows 版。
- 用户 M1 被控端日志（12-14 11:46 那次会话）：14 条 `Encoder did not produce IDR frame when requested!`，开流第一秒就有 5 条，约 350 ms 一条。
- Rickie（Windows，RTX 5080）今天的日志：DRM 保护内容警告 315 条（每 10 秒一条）、`NvEnc: gpu doesn't support YUV444 encode` 和 `NvEncUnregisterAsyncEvent() failed: NV_ENC_ERR_DEVICE_NOT_EXIST` 各 20 条（每次探测编码器各一条）、`Unable to find MAC address` 22 条。12-13 旧版里每 10 秒一条的 `Failed to sync desktop to thread`，0.1.39 之后的日志里已经没有了。

### 根因

- Mac 那条报错是误报。在 M1 上用 Sunshine 同一份 FFmpeg 写了小程序实测（软件帧和 CVPixelBuffer 硬件帧都测了，静止画面重复送同一块缓冲也测了）：VideoToolbox 每帧都在送帧那次调用里出包（约 11 ms），要的关键帧 4 次都按时出来了。旧检查拿“这次调用取到的包”去对照“这次送的帧要不要关键帧”；某一帧编码慢、晚出一帧时，取到的是上一帧的包，就报错，其实关键帧下一个包就出来了。
- 卡顿的主因在客户端：M1 控制 Windows 的客户端日志里，Windows 被控（NVIDIA）丢包后客户端只发“作废参考帧”请求，下一帧就恢复；VideoToolbox 不支持这个请求，丢一次包就要一个完整关键帧，等它到之前画面一直停着，没等到就约 350 ms 再要一次。这一点这次没改（见“还没做”）。
- NVENC 那两条：探测 AV1 时 4:4:4 能力检查不过，编码器在登记异步事件之前就退出了，清理时却照样去注销这个从没登记过的事件；“不支持 YUV444”本身是探测出来的能力结果，不是故障。
- DRM 警告：上游怕 `ProtectedContentMaskedOut` 时真时假，每 10 秒补报一次；网页视频开着一天就是三百多条。
- MAC 地址：组网地址在隧道网卡上，本来就没有硬件地址；客户端每次查询服务端信息都报一次。

### 修法（Sunshine 补丁 0013、0014）

- 0013 idr-tracker：按包上的帧号（pts）对到发出请求的那一帧；那一帧的包不是关键帧、或那一帧被编码器丢了（后面的包先出来），才算真漏，下一帧自己再带一次关键帧标记，不用等客户端约 350 ms 后重发请求。真漏时记一条警告。
- 0014 quiet-encoder-logs：NVENC 只注销登记过的异步事件，“不支持 YUV444”改成 info；DRM 警告每次截屏只报一次；“找不到 MAC 地址”每个地址只报一次（Windows、Mac）。

### 复现与验证

- 单元测试 `upstream/sunshine/tests/unit/test_idr_tracker.cpp`（googletest，6 条）：本机 MSYS2 UCRT64 编译运行全过；把核对改回旧的“只看这次调用”，“上一帧的包晚出来”那条失败。
- M1 实测程序（不进仓库）：硬件帧 70/70 当次出包，按旧检查会报错的次数为 0，说明真实会话里的报错只在编码变慢的那一刻出现。
- Mac 版 Sunshine 在 M1 上编译通过，二进制里有新的提示文字；Windows 版编译结果见 0.1.47 核验页。
- 还要真机看：装上 0.1.47 后，Mac 被控会话的日志里不该再有成串的这条报错；Rickie 的日志里不该再有 DRM 警告刷屏和每次探测两条 NVENC 错误。

### 还没做

- Mac 被控丢包后要等完整关键帧（VideoToolbox 不支持作废参考帧），这是 Mac 被控卡顿的主因。可选做法：降低 Mac 被控时的默认码率、加大前向纠错比例，或者限制关键帧大小。要先拿到一次 Mac 控制 Mac 时控制端的 Moonlight 日志（在控制端 Mac 的 /private/tmp/Moonlight-*.log），确认丢包率再定。
