---
group: 需求
num: 005
title: 组网绕过本机 VPN · 实测证据
summary: 已验：单测 8 条、Rickie 上只读识别出两个地址族的绕行网关；待验：装 0.1.38 后真机直连、路由不进永久配置、找中继的位置。
order: 2.5
---

## 已验（2026-12-13）

| 测试 | 结果 | 证据 |
|---|---|---|
| T-R501-1、T-R501-2、T-R502-1、T-R503-1、T-R503-2、T-R504-1、T-R504-2 | 通过 | `go test ./net/vpnbypass`（`src/svc/net/vpnbypass/bypass_test.go`） |
| T-R501-3 | 通过：Rickie（开着 IKEv2 全隧道）上读出 IPv4、IPv6 绕行网关都在 | `TestSystemGatewaysReadOnly`，只读，没加删路由 |
| 全量 | `go test ./...` 全过；`tools/check/all.py` 全过；Win、Mac 都能编译 | 本地 |

调查时的实测（spec.md「已查到的事实」的来源）：

- Rickie 的物理网卡 `IgnoreDefaultRoutes`：IPv4、IPv6 都是 Enabled；VPN「Rickie Home PC」是 Windows 自带 IKEv2、`SplitTunneling False`。
- 指定发包网卡的实验：IPv6 报 10049、IPv4 报 10051；不指定时 IPv4 经 VPN 有回应。
- 公司软路由（onepiece-23f）经组网 ping Rickie：IPv6 直连 3 毫秒（10:5x，ChatGPT 改好 /64 路由之后）。软路由自己的 netcheck：最近中继达拉斯 259 毫秒（它自己的流量也走代理）。

## 待验（装 0.1.38 后，T-R503-3）

1. 先停用 ChatGPT 的计划任务 `Homeward-Tailscale-IPv6-Direct`，再删它加的 /64 路由（它自带 `-Rollback`），确认直连靠的是我们的路由。
2. 组网服务日志出现“绕过本机 VPN：IPv4 网关=true IPv6 网关=true，加 N 条”。
3. Rickie 到 DESKTOP-4L4MS43 直连；`home is now derp-…` 不再是 dfw。
4. `Get-NetRoute -PolicyStore PersistentStore` 里没有我们加的路由（跃点 3 的单地址路由只在当前运行的路由表里）。
5. 断开 VPN 后 15 秒内我们的路由全删；服务退出时也删。

## 附：0.1.38 装上后的观察（2026-12-13）

- DESKTOP-4L4MS43 已是 0.1.38，Rickie 控制它直连、延迟 2 毫秒（用户截图统计）。Rickie 本机的路由检查待用户停掉 ChatGPT 计划任务后做。
- 用户反馈的“拖动画面轻微卡顿”与本需求无关：被控端推流日志里会话中每 5 秒重建一次采集和编码器，0.1.39 加原因日志另查。

## R-506：Mac 开着 VPN（2026-12-29，用户的 M1，系统自带 IKEv2 全隧道）

| 看什么 | 结果 |
|---|---|
| Tailscale 自己选的网卡 | `ipsec0`（VPN） |
| 从 VPN 发 STUN | IPv4 通，IPv6 四个都不回 |
| 从 Wi-Fi 发 STUN | IPv4、IPv6 四个都回，每个都比走 VPN 快几十到一百多毫秒 |
| 日志对照 | 没连 VPN 时到公司电脑走公网 IPv6 直连、中继在东京；VPN 在用时中继跳到达拉斯，09:46:45 断开那会儿又恢复直连 |
| 新代码（T-R506-4） | 选网卡前 IPv6 回 0 个，选之后 3 个全回 |

还没做：装上新版后看到公司电脑是不是显示直连（T-R506-5）。
