---
group: 001-一体化远控
num: 5
order: 2.5
title: 实测证据
summary: 程序真正跑起来后按验收标准逐条走一遍。现在只有 K-01 的单机部分：真主界面 + 真组网服务（假组网）走通设备列表、请求、提示条、放行；出画面要 Win 控制 Mac 真机实测，还没做。
---

## 流程图

```mermaid
flowchart TD
    A["测试全绿"]:::start --> B["假组网起两台电脑<br/>tools/dev/fake_pair.py"]:::step
    B --> C["主界面连控制端<br/>后台模式连被控端"]:::step
    C --> D["点连接：提示条 → 回报 → 放行"]:::step
    D --> E{"握手推流进程"}:::decide
    E -->|单机假组网| F["失败提示，对方提示条收起"]:::step
    E -->|真机| G(["出画面（待真机实测）"]):::gate
```

这份文件随切片补充。K-01 的完成标准是“同账号的 Win 电脑在列表里看到 Mac，点连接出画面，不输 PIN，被控端先显示提示条”。下面已验的是单机能验的部分，出画面那一条要用户的 Mac，见最后一节。

## 运行环境

| 项 | 值 |
|---|---|
| 提交 | `1c81776`（主界面）；moonlight 分叉 `8beb36d8`（ui-home）、`51d32456`（client-skip-pin）；Sunshine 分叉 `70da08e` |
| 启动命令 | `python tools/dev/fake_pair.py`；`set ONEDESK_IPC=<控制端地址>` 后运行 `build\mlq\app\release\Moonlight.exe`；`set ONEDESK_IPC=<被控端地址>` 后运行 `Moonlight.exe --agent` |
| 运行方式 | 本机 Windows 11；组网服务是测试构建（build tag fakenet），两台“电脑”在同一台机器上 |
| 数据 | 假组网：书房电脑（Win）、MacBook Pro（Mac），同一个组网账号 alice，都开了允许被控 |

假组网没有真推流进程：`fake_pair.py` 替推流进程订阅 hostctl 指令、收到踢人就回报，和验收驱动一样。屏幕当时锁着，截图用 PrintWindow 抓窗口，按钮用 Windows UI Automation 按（顺带验证了按钮对读屏软件可用）。

## 逐条验收

### R-002 看到同账号的设备

通过（单机）｜主界面设备页列出组网服务推来的两台设备：本机一行标“（本机）”、状态“可被控”、没有连接按钮；Mac 一行显示系统版本、绿色“直连 0 毫秒”和“连接”按钮。

![设备页](evidence/k01-ui-devices.png)

### R-012 被控端先显示提示条再推流

通过（单机）｜点连接后，被控端后台模式在屏幕顶部居中弹出提示条“alice（书房电脑）正在控制这台电脑”，带“断开”；第一帧画完才回报组网服务，组网服务收到回报才给控制端放行。

![被控端提示条](evidence/k01-agent-banner.png)

```text
00:00:15 - Qt Info: onedesk: 后台模式收到提示条 "80d140bd28ea4b8951825a11103f230d"
00:00:15 - Qt Info: onedesk: 提示条已显示，回报组网服务 "80d140bd28ea4b8951825a11103f230d"
```

控制端随后显示“正在打开 MacBook Pro 的画面…／对方已允许”，Mac 一行的状态变成蓝色“正在被 alice 控制”。

![控制端已放行](evidence/k01-ui-preparing.png)

### R-005 不输 PIN 出画面

未验（要真机）｜单机上放行之后的握手连的是假组网地址 100.64.0.2，没有推流进程，按预期失败。失败时控制端显示原因，并通知对方结束会话，对方提示条随即收起；点“好”后再点连接，提示条能再次弹出。

![握手失败的提示](evidence/k01-ui-handshake-failed.png)

真机要验的（Win 控制用户的 Mac，用户在电脑前时做）：

1. 两台都退出官方 Tailscale，以管理员身份手动运行发布构建的组网服务，登录同一个账号（用户 2026-12-09 的选择）。
2. Mac 上运行 Sunshine 分叉（带 host-authorize-hook）和 `Moonlight --agent`；Win 上运行主界面。
3. 点连接：Mac 先出提示条，Win 出 Mac 的画面，全程不出现 PIN。
4. 关串流窗口：Mac 的提示条收起。
