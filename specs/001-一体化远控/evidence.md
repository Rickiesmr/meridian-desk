---
group: 001-一体化远控
num: 5
order: 2.5
title: 实测证据
summary: 程序真正跑起来后按验收标准逐条走一遍。K-01：真主界面 + 真组网服务（假组网）走通设备列表、请求、提示条、放行，出画面要 Win 控制 Mac 真机实测，还没做。K-03：首次向导、本机设置的允许被控和权限清单、对方设备列表的状态跟着变，单机走通；Mac 推流进程回报权限、开机自启要真机。K-02：设备列表的分组、过滤、搜索、离线、版本过旧、中继和重新检测，单机走通并截图。K-07：守护推流进程和远程重启，单机走通并截图。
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

## K-05 逐条验收

自动验收（`python tools/test.py`，内含 `tests/acceptance/run.py`）：全部检查通过，验收 57 条里 13 条通过、44 条待做、0 条失败。这一片新变绿的是 T-R011-1、T-R012-2、T-C4-1、T-C4-2、T-C4-3；K-01、K-03 的 8 条仍绿。T-R012-1、T-R012-3 的被控端是 Mac，留在待做，真机验（见最后一节）。

### R-012 点断开 1 秒内结束

通过（自动验收 T-R012-2）｜被控端提示条上点“断开”：组网服务给控制端发 `Ended{ENDED_BY_HOST}`，再让推流进程踢掉那一路，收到“已踢掉”后提示条消失；驱动量从点击到画面停的时间，在 1 秒内。

### R-011 Win 停在登录界面仍能连

通过（自动验收 T-R011-1）｜假组网里 Win 重启后停在登录界面（没有用户，后台模式没在跑）：组网服务判定为例外，不等提示条直接放行，控制端拿到放行码。把这个例外删掉（`showBanner` 里不看控制台状态），T-R011-1 变红，已恢复。

### 例外结束后补出提示条（D-16 的 1 秒 / 3 秒）

通过（单元测试 + 真后台模式冒烟）｜

- `src/svc/admission/exception_test.go` 10 条：解锁 1 秒内补出则会话继续、没补出则结束（`BANNER_FAILED`）；刚登录放宽到 3 秒；锁屏前那次显示的迟到回报不算补出；补出计时和 60 秒宽限各走各的。`admission` 覆盖率 94.7%。
- `tools/dev/banner_restore_smoke.py`：真的 `Moonlight.exe --agent` 接假组网。放行用 0.20 秒；锁屏再解锁，后台模式回报第 2 次显示（`show_seq` 2），会话继续；锁屏后杀掉后台模式再解锁，时钟推进 1 秒，会话以 `BANNER_FAILED` 结束并踢人。日志 [evidence/k05-banner-restore-smoke.txt](evidence/k05-banner-restore-smoke.txt)。

### 并发测试 T-C4（第 4 步反例在真代码上重放）

通过（自动验收 `tests/acceptance/test_concurrency.py`）｜

- T-C4-1（F1）：推流进程的“已踢掉”故意压住，这期间本人来请求，回“正在被控制”，提示条不收；放出“已踢掉”后才放本人，任何时刻最多一路画面。
- T-C4-2（F2）：会话中杀掉组网服务，推流进程那边的规则由 `src/host/test/smoke.py` 在真的推流进程代码上量：指令流断开后 0.000 秒断开全部客户端（要求 1 秒内），之后开流回 `UNAVAILABLE`。日志 [evidence/k05-host-smoke.txt](evidence/k05-host-smoke.txt)。组网服务重启后控制端重连被拒，由验收测试验。
- T-C4-3（F4）：后台模式的回报压住，先送上一次请求的迟到回报，不放行；再送这一次的才放行。
- 在 `machine.go` 上故意改坏（不等“已踢掉”、不核对回报是哪一次请求的），T-C4-1、T-C4-3 分别变红，跑完恢复。日志 [evidence/k05-mutation.txt](evidence/k05-mutation.txt)。
- 模型检查（T-C4-4）：加锁屏、注销两种故障和修复 F5 后 13 项全部符合预期，输出在 `verification/last-run.md`。

### 回报来源校验

通过（单元测试）｜`node/local_test.go`：不是控制台会话里登记的主界面程序（取不到身份、别的会话、别的程序路径）调 `WatchHost` 被拒、调 `ReportBannerShown` / `AnswerRequest` 回 `PERMISSION_DENIED`。`localcreds_windows_test.go` 开一条真的命名管道，取到的对端进程号、会话号、程序路径都对。测试版组网服务（假组网）不校验，生产版取不到身份一律不认。

### K-05 还要真机验的

1. T-R012-1、T-R012-3：被控端提示条 10 分钟后仍在、控制方按 Alt+F4 / ⌘W 关不掉；推给控制方的画面里没有提示条（Win `WDA_EXCLUDEFROMCAPTURE` 对推流采集是否生效；Mac `NSWindowSharingNone` 在 macOS 15 上是否被 ScreenCaptureKit 认）。
2. T-R012-4：Win 锁屏、UAC 安全桌面时没有提示条，回到普通桌面 1 秒内补出；Win 刚登录时组网服务把后台模式拉进新会话、3 秒内补出（要先 `onedesk-svc install` 装成系统服务，这台电脑没装）。
3. Mac：`ioreg` 判锁屏是否准、`LOCAL_PEERCRED` 取对端身份是否对。

## K-02 逐条验收

环境同上（一台 Windows、假组网、组网服务测试构建）。自动验收用 `python tools/test.py`；界面用 `python tools/dev/fake_pair.py --fleet` 起一整套电脑（本机、MacBook Pro、客厅电脑直连被挡、旧电脑说协议 1.0、bob 分享的爸爸的电脑、开了 FileVault 后离线的办公室 iMac、不该显示的 iPhone 和 NAS），真主界面连控制端，用系统无障碍接口（UI Automation）点行、点分段、点“重新检测”、往搜索框里填字，PrintWindow 截图（`evidence/k02-ui-*.png`）。

### R-004 设备列表

1. 自动：T-R004-1（分组：我的电脑 2 台加本机、分享给我的 1 台，iPhone 和没装的设备不显示）、T-R004-3（装了官方客户端多出的节点不显示）通过；T-R004-2 照旧待实现（要关允许被控的列表文字，已由 K-03 的 T-R003-1 覆盖同一行为）。
2. 合并多节点、本机旧节点并进本机行、分享出去的节点不显示、两个离线节点取晚的：Go 单元测试 `src/svc/node/list_test.go`。
3. 界面：`k02-ui-all.png` 两组标题、本机行、离线行变淡；`k02-ui-shared.png` 切到“分享给我的”只剩爸爸的电脑，第二行“bob 分享”，检查器跟着换到这台；`k02-ui-search.png` 搜“厨房”没有结果时写“没有叫‘厨房’的电脑”。

### R-008 直连 / 中继和重新检测

1. 自动：T-R008-1（中继时看得到原因和三步处理）、T-R008-2（放开直连后点“重新检测”，10 秒内列表变直连）通过。
2. 界面：`k02-ui-relay.png` 客厅电脑走中继，检查器画橙色弧线“经东京中继转发”和编号的处理步骤；`k02-ui-recheck.png` 点“重新检测”后状态变“中继 85 毫秒”（假组网回的延迟）。延迟没测过时只写“直连”“中继”，不写“0 毫秒”。

### R-017 版本兼容

1. 自动：T-R017-1（不兼容显示“版本过旧，需升级到 ≥ x.y”、点不了连接、`ipc.Connect` 回 `VERSION_TOO_OLD`）、T-R017-2（兼容时正常连）通过。
2. 界面：`k02-ui-tooold.png` 旧电脑的胶囊和检查器写“版本过旧，需升级到 ≥ 0.2”，下面一行说明是那台电脑要升级；连接按钮不可点。

### R-011 FileVault 的 Mac 重启后离线

1. 自动：T-R011-3（重启后未解锁显示“离线”，点开有 FileVault 说明）通过。
2. 界面：`k02-ui-offline.png` 办公室 iMac 离线、“1 天前在线”、FileVault 说明，路径画灰色虚线。

### 改坏检查

`evidence/k02-mutation.txt`：改坏版本表、对端缓存、分享分组、重新检测的 ping 结果，各自对应的测试都变红；改回后全绿。

### K-02 还要真机验的

1. E8：两个 Tailscale 账号真分享一次，确认“分享给我的”判断（对端用户不是本人且不是 `ShareeNode`）在真组网上成立。
2. 真组网上 `CurAddr`、`Relay` 和 disco ping 回的直连 / 中继是否和 `tailscale status` 一致；挡住 UDP 41641 后点“重新检测”10 秒内变中继。
3. 检查器的设备渲染图和延迟曲线（设计系统的招牌元素）还没做，随 K-07 的会话统计一起补。

## K-07 逐条验收

环境同上。组网服务测试构建守护的是占位推流进程（`onedesk-svc fakehost`，真进程），驱动按 `host.pid` 结束它、推进假时钟，所以 29 / 31 秒和 5 分钟内外是按真的进程退出、真的计时器算的。

### R-009 守护与远程重启

1. 自动：T-R009-1～6 全部通过（10 秒内拉起；29 秒退出 3 次标异常；31 秒退出不算失败；5 分钟外的失败不累计；5 分钟内累计 3 次标异常；本人远程重启后拉起、标记消失、计数清零）。
2. 单元测试：`src/svc/daemon/supervisor_test.go`（拉不起来算失败、远程重启时旧进程的退出不算、暂停 / 恢复清零）、`src/svc/node/labels_test.go`（“推流服务异常”排在开关前，正在拉起不挡连接）。
3. 改坏检查 `evidence/k07-mutation.txt`：不看重启规则、异常不报给别的电脑、远程重启不清零、远程重启不真的拉起、跑满 30 秒也算失败，5 处各自对应的测试都变红；改回后全绿。
4. 界面：`python tools/dev/fake_pair.py --crash` 让 MacBook Pro 的推流进程连着失败 3 次。`k07-ui-abnormal.png`：列表标“推流服务异常”、连接灰着，检查器写原因和下一步，“远程重启服务”是主按钮；点它之后 `k07-ui-restarted.png`：状态回到“直连”、能连接，按钮下面写“已重启”。
5. 测试跑完没有留下组网服务或占位进程（占位进程读到标准输入关闭就退）。

### K-07 还要真机验的

1. Win：装成系统服务后由守护以 SYSTEM 把 `onedesk-host.exe` 拉进控制台会话（登录界面也能推流，T-R011-1 的真机部分）；换用户登录、会话号变了以后推流进程要跟着重拉进新会话，现在还没做（守护只在进程退出时重拉）。
2. Mac：`onedesk-svc install -host` 登记的 LaunchAgent 由 `launchctl kickstart` 拉起、按进程号盯得住；没人登录时守护暂停、登录后自动拉起。
3. 被分享人点远程重启得到“无权操作”：组网服务已按用户编号判，验收在 K-06 的 T-R006-9。
