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
