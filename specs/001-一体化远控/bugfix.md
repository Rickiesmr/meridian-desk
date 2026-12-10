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
