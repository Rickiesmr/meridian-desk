---
group: 001-一体化远控
num: 9
order: 3
title: 上线计划
summary: 每个版本发布前写在这里：发哪几个文件、发布命令、发完看什么、出问题怎么办。用户在核验台「上线」阶段点通过后才发布；发布命令由用户自己运行（要输入发布证书密码）。
---

## 0.1.49（2026-12-14）

新功能 R-043：系统快捷键跟着鼠标走。鼠标停在远程画面上（窗口、全屏都一样），Alt+Tab、Win+Tab、Win 键、Alt+F4，Mac 控制端的 Command+Tab 等发给被控电脑；鼠标移到顶端工具条上、移出串流窗口、切到本机别的程序时留给本机。一边 Win 一边 Mac 时换成对方的键：Win 控 Mac 的 Alt+Tab 是 Command+Tab、Win+Tab 是调度中心；Mac 控 Win 的 Command+Tab 是 Alt+Tab。Ctrl+Alt+Del、Win+L 系统不让接管，仍归本机。

### 发什么

| 文件 | sha256 前 16 位 |
|---|---|
| `dist/Meridian-Desk-0.1.49-win-x64.msi` | `f2638355b4b218a2` |
| `dist/Meridian-Desk-0.1.49-mac-arm64.pkg` | `25efb79b82b242a0` |
| `dist/Meridian-Desk-0.1.49-mac-arm64.dmg`（随 pkg 一起传，不进清单） | `3e6f8b4ee8af878e` |

包内检查：三个程序 0.1.49、签名证书 83C39FED；Win、Mac 主程序里有工具条通知（`setToolbarHovered`），Mac 主程序里有关全局快捷键的代码，最低系统 14.4；Windows 串流代码重新编过（目标文件和主程序都比改动新）；内嵌令牌读发布仓库 HTTP 200；构建日志没有令牌。单元测试 `tools/dev/syskeys_test.py` 10 条全过，删掉“在工具条上留给本机”那条判断后对应的测试会失败；M1 上实测关、开全局快捷键的系统调用都返回成功，不要额外权限。还没在真机上按键试过（规则不让我在开发机和你的 Mac 上模拟按键），要你按 T-R043-2 试。

### 发布命令（你自己运行，会问发布证书密码）

```
python tools/release/publish.py --notes "鼠标在远程画面上时 Alt+Tab、Win+Tab、Command+Tab 切换被控电脑的程序，移到顶端工具条上切换本机；Win 和 Mac 互控时自动换成对方的切换键。" --pkg dist/Meridian-Desk-0.1.49-mac-arm64.pkg
```

### 上线记录

2026-12-14 20:57 用户运行 publish.py 发布 v0.1.49，是 Latest，7 个文件。清单版本 0.1.49，Win、Mac 的 sha256 和本地包一致（f2638355…、25efb79b…），文件大小也一致。

发布后发现（2026-12-22）：Mac 包漏了固定证书签名，是临时签名，用户更新后要重新授权屏幕录制和辅助功能（0.1.47、0.1.48 也是，见 bugfix.md 同日一节）。从 0.1.50 起由打包脚本自己签并核对。

### 出问题怎么办

发 0.1.50 修。快捷键接管出了问题时，串流中按 Ctrl+Alt+Shift+K 可以临时关掉接管。

## 0.1.48（2026-12-14）

只改一件事：文件传输面板只有点「收起」（或再点工具条按钮、按 Esc）才收，点远程画面、去别处复制文件、鼠标移开都不收（用户 Mac 控制 Mac 试 0.1.47 后定的，见 bugfix.md 同日晚一节）。画质面板照旧点别处就收。

### 发什么

| 文件 | sha256 前 16 位 |
|---|---|
| `dist/Meridian-Desk-0.1.48-win-x64.msi` | `454aaa81020bde61` |
| `dist/Meridian-Desk-0.1.48-mac-arm64.pkg` | `4719043e9dfb2807` |
| `dist/Meridian-Desk-0.1.48-mac-arm64.dmg`（随 pkg 一起传，不进清单） | `237a52f3c562f81d` |

包内检查：三个程序 0.1.48、签名证书 83C39FED；Win、Mac 主程序里是新规则、旧规则 0 处；内嵌令牌读发布仓库 HTTP 200；构建日志没有令牌。复现脚本新代码 4/4 通过；全部检查通过；验收 145 通过、2 待实现、0 失败（第一次跑一条提醒测试偶发失败，单独重跑 3 次和整套重跑都过）。

### 发布命令（你自己运行，会问发布证书密码）

```
python tools/release/publish.py --notes "文件传输面板不会因为点远程画面或别处就收起，只有点「收起」才收。" --pkg dist/Meridian-Desk-0.1.48-mac-arm64.pkg
```

### 上线记录

2026-12-14 20:04 用户运行 publish.py 发布 v0.1.48，是 Latest，7 个文件。清单版本 0.1.48，Win、Mac 的 sha256 和本地包一致（454aaa81…、4719043e…），文件大小也一致。

### 出问题怎么办

发 0.1.49 修。

## 0.1.47（2026-12-14）

用户在对话里说“推到 git，我在线更新”：直接发正式版，测试包就是正式包（打包后代码没动过，没有重打）。核验台「0.1.47 测试包」阶段还没点通过。

### 发什么

| 文件 | sha256 前 16 位 |
|---|---|
| `dist/Meridian-Desk-0.1.47-win-x64.msi` | `2bf52356c160cfdb` |
| `dist/Meridian-Desk-0.1.47-mac-arm64.pkg` | `1f7c8baa958f12e0` |
| `dist/Meridian-Desk-0.1.47-mac-arm64.dmg`（随 pkg 一起传，不进清单） | `0a03dc163b794a22` |

内容见 [0.1.47 核验页](v0.1.47.md)：文件传输面板点别处收起；推流编码器报错（Sunshine 0013、0014）。

### 发布命令（你自己运行，会问发布证书密码）

```
python tools/release/publish.py --notes "文件传输面板点别处就能收起；推流日志不再反复报编码器错误，Mac 被控漏了关键帧时自己补要。" --pkg dist/Meridian-Desk-0.1.47-mac-arm64.pkg
```

### 发完看什么

- GitHub 发布页 v0.1.47 是最新版，带版本号和固定名的 MSI、DMG，pkg、update.json、update.json.sig 都在；清单里的哈希和上表一致。
- 装着 0.1.46 的电脑在设置里能看到 0.1.47 并在线更新。
- 更新后读 Rickie 和 M1 的推流日志：DRM 警告、NVIDIA 探测错误不再刷屏；Mac 被控会话里“没按要求出关键帧”不再成串。

### 出问题怎么办

- 发 0.1.48 修（MSI 允许降级装回 0.1.46，见 package_win.py 的 MajorUpgrade AllowDowngrades）。

## 0.1.46（2026-12-14）

### 发什么

0.1.46 测试包的核验阶段已经在 2026-12-14 通过。下面三个文件就是正式包，没有重打：打包后只加过文档提交，代码和打测试包时一样（提交 `3254326`）。

| 文件 | 大小 | SHA-256 前 16 位 |
|---|---|---|
| `dist/Meridian-Desk-0.1.46-win-x64.msi` | 59.0 MB | `bc36c3b38bbee55e` |
| `dist/Meridian-Desk-0.1.46-mac-arm64.pkg` | 106 MB | `d9caf958db663d2f` |
| `dist/Meridian-Desk-0.1.46-mac-arm64.dmg`（随 pkg 自动一起传，不进更新清单） | 112 MB | `d8e5766f5caeb457` |

包内检查（版本、签名、令牌真读发布仓库 200、改动都编进去了）见 `v0.1.46.md`「构建和包内检查」。

### 发布命令（你自己运行，会问发布证书密码）

```powershell
python tools/release/publish.py --notes "Mac 控制 Mac 能用 Command；远程默认开窗口；连接更快；登录页可以复制登录链接；Mac 开着 Clash Verge 的 TUN 也能登录。" --pkg dist/Meridian-Desk-0.1.46-mac-arm64.pkg
```

先想看清单再传，可以加 `--dry-run`。

### 发完看什么

- 发布仓库里有 v0.1.46，带 MSI、pkg、dmg 和签名过的清单（我读回核对）。
- 已装的电脑在本机设置里能看到 0.1.46 并更新成功（Rickie 更新后我读版本号）。
- 从 23 楼连一次 Rickie：我读 Rickie 的 Sunshine 日志，放行到开流应从约 5 秒降到约 1.5 秒；Rickie 重启后第一次被连接时不再出现“Encoder reenumeration is required”。
- Mac 开着 Clash Verge 的 TUN：登录和到 Rickie 的“直连”都正常（你来试，我读 Mac 的组网服务日志）。

### 发布前还没在真机上验的

- 连接提速的实际秒数（Rickie 还是 0.1.45，15:57 以后没有新的连接）。
- Mac 控制 Mac 的 Command、Clash Verge 开 TUN。
- 这三项代码路径、单元测试和包内检查都过了，只差真机数字；出问题照下面“出问题怎么办”处理。

### 出问题怎么办

- 更新程序不会自动降级，回滚靠发一个修好的新版本（0.1.47）：改好、走核验台、再发。
- 等修好的那段时间，出问题的电脑可以从发布仓库下 0.1.45 的安装包手动覆盖装回去（安装包允许降级：装 0.1.45 时自动先卸掉 0.1.46，ProgramData 里的设置和登录保留，`tools/build/package_win.py` 的 MajorUpgrade AllowDowngrades）。
- 只坏一件时可以先绕开：
  - 登录卡住就退出 Clash Verge 再登录；
  - 想要全屏就点工具条的「全屏」；
  - 连接慢不影响能不能用。
