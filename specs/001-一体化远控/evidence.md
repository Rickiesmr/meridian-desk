---
group: 001-一体化远控
num: 5
order: 2.5
title: 实测证据
summary: 程序真正跑起来后按验收标准逐条走一遍。K-01：真主界面 + 真组网服务（假组网）走通设备列表、请求、提示条、放行，出画面要 Win 控制 Mac 真机实测，还没做。K-03：首次向导、本机设置的允许被控和权限清单、对方设备列表的状态跟着变，单机走通；Mac 推流进程回报权限、开机自启要真机。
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
| 提交 | K-03：`7633a6c`（组网服务）和本次提交（主界面、系统服务注册）；K-01：`1c81776`（主界面）；moonlight 分叉 `8beb36d8`（ui-home）、`51d32456`（client-skip-pin）；Sunshine 分叉 `70da08e` |
| 启动命令 | `python tools/dev/fake_pair.py`（K-03 用 `--fresh --mac-perms none`：控制端刚装好、Mac 缺权限）；`set ONEDESK_IPC=<控制端地址>` 后运行 `build\mlq\app\release\Moonlight.exe`；`set ONEDESK_IPC=<被控端地址>` 后运行 `Moonlight.exe --agent` |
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

## K-03 逐条验收

自动验收（`python tests/acceptance/run.py`）：T-R003-1～3、T-R011-2、T-R016-1 绿，K-01 的 T-R002-1、T-R005-1 仍绿，另有 T-R004-2（关允许被控后对方看到“未开放控制”）顺带变绿，共 8 条通过、0 条失败。变异检查：把“要防睡眠”的规则改成永远不要，T-R016-1 变红；去掉“等待本机登录”标签，T-R011-2 变红。T-R011-1（Win 登录界面可连）随 K-05，T-R011-3（FileVault 重启后显示离线）随 K-02，现在是待做。

下面是单机走主界面：`fake_pair.py --fresh --mac-perms none` 起控制端（刚装好，没登录、没开允许被控）和 Mac（缺屏幕录制、辅助功能），两个主界面窗口分别连两台。

### R-003 允许被控和权限引导

通过（单机）｜控制端主界面一打开就进首次向导；点登录后等浏览器授权（假组网 3 秒后自动完成），完成后自动可以继续。

![首次向导欢迎页](evidence/k03-wizard-welcome.png)

“允许被控”一步默认开着；Windows 的权限清单只有防火墙，已授权，可以继续。

![首次向导允许被控](evidence/k03-wizard-allow.png)

控制端设备页里 Mac 显示“缺少权限”，连接按钮灰着；Mac 那台的本机设置显示“缺少权限”，屏幕录制、辅助功能各一个“去授权”。

![对方缺少权限](evidence/k03-devices-missing-permission.png)

![本机设置缺少权限](evidence/k03-settings-missing.png)

在 `fake_pair.py` 里输入 `grant 屏幕录制`、`grant 辅助功能`（模拟推流进程回报 `ReportPermissions`）：两个窗口都不用重启，Mac 本机设置变成“已授权 / 可被控”，控制端的 Mac 一行变成“直连”，连接按钮可点。

![本机设置已授权](evidence/k03-settings-granted.png)

![对方可被控](evidence/k03-devices-ready.png)

在 Mac 的本机设置关掉“允许被控”：说明变成“关着：别人看得到这台电脑，但连不了。”，“接着电源时不睡眠”跟着变灰；控制端的 Mac 一行马上变成“未开放控制”，连接按钮灰着。开关用 Windows UI Automation 拨的，开关对读屏软件可用。

![本机设置关着](evidence/k03-settings-off.png)

![对方未开放控制](evidence/k03-devices-not-open.png)

### R-011 Mac 等待本机登录

通过（自动验收 T-R011-2）｜假组网里 Mac 重启后没人登录：组网服务照常在线，对方列表里显示“等待本机登录”，请求控制回 `WAITING_LOGIN`；登录后变回可被控。开机自启的注册（`onedesk-svc install`）没在这台电脑上跑：它会注册真的系统服务，留到真机和安装包（K-12）一起验。

### R-016 接着电源时不睡眠

通过（自动验收 T-R016-1）｜允许被控、开关开着、接着电源时组网服务向系统声明防睡眠，假组网里空闲 30 分钟不睡；拔掉电源或关掉开关就撤销声明（这两条由 `src/svc/guard/guard_test.go` 的规则单测覆盖）。本机设置里的开关见上面截图。真机上 Win 用 `PowerSetRequest`、Mac 用 `caffeinate -s`，还没在真机上看过睡眠计时。

### K-03 还要真机验的

1. Mac 推流进程启动时检查屏幕录制、辅助功能并调 `ReportPermissions`（推流进程这边还没写）；授权后推流进程要不要重启（实验 E9）。
2. 安装后重启电脑：Win 系统服务和后台模式自动起来；Mac 停在登录窗口时对方显示“等待本机登录”，登录后可连。
3. Win 防火墙三条规则只放行组网地址；接着电源空闲超过系统睡眠时间仍能连上。
