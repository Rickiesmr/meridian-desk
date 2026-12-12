---
group: 需求
num: 003
title: Mac 安装与权限引导 · 实测证据
summary: 在用户的 M1 Mac（macOS 27.2）上编出 .pkg 并做了不安装的检查；安装、授权、Windows 控制 Mac 等真机项等用户早上装。
order: 2.5
---

## 2026-12-12 第一个 Mac 安装包（0.1.20）

编译机：用户的 MacBook Pro（Apple M1，macOS 27.2.1，16 GB），经组网 SSH 远程编译（地址不写进仓库）。
命令：`tools/build/mac_upstreams.sh`，然后 `ONEDESK_CMAKE=<CMake 3.31> tools/build/package_mac.sh`。

产物：`dist/Meridian-Desk-0.1.20-mac-arm64.pkg`，127,126,530 字节，SHA-256 `6d392ce5954339a64944e553688818ca2f686d21df00065a844a0bd2d4c6f541`。
已复制到用户 Mac 的桌面。临时签名，不带发布仓库令牌。

| 验收点 | 结果 | 证据 |
|---|---|---|
| 三个上游按基线标签拉、补丁全部打上 | 通过 | `mac_upstreams.sh` 输出：tailscale 最后一个补丁 repunch-restun、sunshine rtsp-launch-window、moonlight-qt cursor-in-video，`MAC_UPSTREAMS_OK` |
| 三个组件都在 Mac 上编出来 | 通过 | `package_mac.sh` 跑到 `PACKAGE_MAC_OK`。踩过的坑见下 |
| 包里没有指向编译机 Homebrew 的库 | 通过 | 包里每个程序和 dylib 跑 `otool -L`，没有 `/opt/homebrew`、`/usr/local` |
| 包里程序和库都不要求高于 27.2 的系统 | 通过 | 打包脚本「检查最低系统版本」一步逐个读 `LC_BUILD_VERSION` 的 minos |
| 签名完整 | 通过 | `codesign --verify --deep --strict` 通过（临时签名） |
| T-R038-2 包元数据 | 通过 | `pkgutil --expand` 看 Distribution：`hostArchitectures="arm64"`、`os-version min="27.2"`；PackageInfo `relocatable="false"`、没有 `<relocate>` 项、`install-location="/"`、带 preinstall 和 postinstall |
| 主界面在 Mac 上能起、界面模块带齐 | 通过 | 假组网 `fake_pair.py --mac-perms none`，从拼好的 .app 启动主界面连「MacBook Pro」那台，跑 25 秒没退出；日志只有 `NavItem.qml:121 PauseAnimation duration < 0` 的警告（Windows 上同样有，和 Mac 无关），没有找不到 QML 模块、没有组件加载失败 |
| 推流程序、组网服务能加载自带的库 | 通过 | `onedesk-host --help` 正常打印用法、退出码 0；`onedesk-svc` 正常报“不认识的子命令” |
| T-R038-1 安装、自启、自动打开 | 没实测 | 要管理员密码，等用户装 |
| T-R039-1、T-R039-2 向导停在授权、授权后自动打勾 | 没在 Mac 上实测 | 向导卡口和 Windows 上用假组网验过的是同一份 QML；Mac 上要用户真授权 |
| T-R040-1 推流进程回报权限、授权后自己重启 | 没实测 | 代码在 `src/host/onedesk_host_mac.cpp`、`onedesk_host.cpp`；没在开发时跑真推流进程，免得半夜在用户屏幕上弹授权提示 |
| T-R041-1 Windows 控制 Mac | 没实测 | 要装好、授权后从 Windows 连 |

### 编译时踩过的坑（都已写进打包脚本）

1. Homebrew 的 CMake 4.5 配置 Sunshine 自带的 Boost 1.89 报 `source_group ... is not a prefix`：用一个 3.31 的 CMake（`python3 -m venv` 里 `pip install "cmake<4"`，`ONEDESK_CMAKE` 指过去）。
2. 部署目标 13.0 时 libdisplaydevice 用的 `std::format` 报 `to_chars is unavailable: introduced in macOS 13.3`。
3. Homebrew 的库按编译机系统编：OpenSSL 要 26.0、Qt 要 27.0、freetype、miniupnpc 等要 27.2。整包最低系统定为 27.2，`MACOSX_DEPLOYMENT_TARGET` 也给 go build 的 cgo 部分。
4. PlistBuddy 的 `Set` 带空格的值写不进去：改用 `plutil -replace`。
5. pkgbuild 默认把 .app、.framework 当可搬迁：机器上别处有同标识的程序时会装到那里。改成全部不可搬迁。

### 测试后清理

假组网收到 `quit` 后退出，喂命令的 `tail` 按命令行结束。主界面冒烟时会自己拉起一个后台模式进程（`--agent`），它不理普通的结束信号，按进程号强制结束。Mac 上没有留下测试进程。

## 2026-12-12 用户 M1 Mac（macOS 27.2.1）真装 0.1.20～0.1.31

逐版装、逐个问题修。日志来自 Mac 上的组网服务日志 `/Library/Application Support/onedesk/logs/svc.log`、推流日志 `~/Library/Application Support/Meridian Desk/host/sunshine.log`，以及系统隐私授权库（只读查询）。

| 验收点 | 结果 | 证据 |
|---|---|---|
| 安装后组网服务起得来 | 0.1.20 不行，0.1.21 起通过 | 0.1.20 一启动就退出：`security -i` 一行只读约 4096 字节，推流身份写不进钥匙串。改成拆段存（`store_darwin.go`），Mac 上 `go test ./pairing -run Keychain` 用 5000 字节测过 |
| 关掉窗口能退出、点图标能打开 | 0.1.21 起通过 | 后台模式不进程坞（LSUIElement），点 App 图标由后台模式拉起主界面 |
| 推流程序起得来 | 0.1.22 起通过 | 用户另装的 Homebrew Sunshine 占着 47984/47989/48010。软件显示“推流端口被别的程序占着”，用户停掉 Sunshine 后日志出现“推流端口空出来了，重拉推流进程”。数据目录和 Sunshine 分开（补丁 0005） |
| 蓝色图标 | 0.1.22 起通过 | Info.plist 的 `CFBundleIconFile` 是 meridian.icns |
| 升级后授权仍然有效 | 0.1.23 起通过 | 推流程序改用本地证书签名，授权库记下的条件是 `certificate leaf`，不再是某一版程序的指纹 |
| 旧授权失效时自动清掉 | 0.1.25 起通过 | svc.log 记了两次“已清除失效的隐私授权”：11:45 清辅助功能，11:56 清屏幕录制 |
| 授权后不用重启就生效 | 0.1.26 起通过 | 用户打开开关后，推流程序自己重启，11:57:54 回报“屏幕录制=有 辅助功能=有” |
| Windows 列表里能看到 Mac | 通过 | 官方 Tailscale 客户端开着时，它占用整段 100.x 路由，Windows 列表里看不到 Mac。用户退出官方客户端后能看到。0.1.24 起向导会检测官方客户端 |
| Windows 控制 Mac | 0.1.26 通过 | 用户确认能看到画面、能用键盘鼠标操作。0.1.24 时开流报 503，日志写的是 `No screen capture permission`：当时软件用“读窗口标题”兜底判断屏幕录制，判错了，0.1.26 已删掉这个兜底 |
| Mac 控制 Windows | 通过 | 用户从 Mac 控制 DESKTOP-4L4MS43 能用。对方断开后，软件只显示“连接已结束”，不再弹“会话已终止 -1”（0.1.24 起） |
| Windows 控制 Mac 时光标跟手 | 0.1.27 通过 | 两边都装 0.1.27 后用户确认“都正常了”。Mac 截屏不再带光标（补丁 sunshine 0006），被控端是 Mac 时控制窗口一直显示本机光标（补丁 moonlight 0013）。Mac 上 12:16:48 装好 0.1.27，12:20:49 推流日志出现 `CLIENT CONNECTED` |
| Mac 界面动画不卡 | 0.1.27 通过 | 用户确认。改用 Qt 默认的多线程渲染（补丁 moonlight 0014）。改之前在这台 Mac 上测同一段动画：单线程每 3 秒掉 8～11 帧（超过 20ms），多线程 1～4 帧 |
| 开流、断开后界面不卡死 | 0.1.27 通过 | 用户控制过之后，主界面进程从 12:16:48 一直运行到 14:23 仍在，占用 0% CPU，没有卡死 |
| 数字不被拉宽 | 0.1.27 通过 | 用户确认。Mac 上不再把字体名设成空值，改用系统默认字体 |

| 开流前叫醒屏幕、Win 控制 Win 不黑屏 | 0.1.28 起，用户确认 | 0.1.27 时 Mac 闲置 30 分钟关屏后连过来报 503，推流日志写“没有亮着的显示器，没法探测编码器”；Win 控制 Win 黑屏，控制端日志显示一直收到约每秒 28 帧，黑的是被控端截到的画面 |
| Win 控制 Mac 复制粘贴快捷键 | 0.1.28 起，用户确认 | 对调 Ctrl 和 Command（moonlight 0015） |
| Mac 上发送浮窗看得到、文件传输能用 | 0.1.28 起，用户确认 | Qt 工具窗口在 Mac 上随程序离开前台藏起来，设了 `_q_macAlwaysShowToolWindow` |
| 串流工具条左右拖、等待页动画、Win 发送浮窗不卡 | 0.1.28 起，用户确认 | 后台模式改多线程渲染；等待页动画开关原来读的是被藏起来的转圈 |
| 不显示蓝色提示条、发送浮窗展开收起动画 | 0.1.29，用户确认“都正常” | 提示条窗口留 1 像素透明照常回报放行推流 |
| Mac 上点发送浮窗不弹主界面 | 0.1.30，用户确认“不弹了” | 后台模式被叫到前台时鼠标在自己窗口上就不开主界面 |
| 控制 Mac 时 Caps Lock 切换输入法 | 0.1.31，用户确认“能切换” | moonlight 0017：Caps Lock 换成 Control+空格 |
| 侧栏“本机设置”红点大小 | 0.1.33 修好，本机真程序验过 | 0.1.24 起代码写的是 16 高，用户截图里仍是整行高（约 38）。用编好的主界面连测试组网服务（发布页放一个假新版本让红点出现）、日志打出高度，查到是侧栏启动时先收起再展开、锚点切换那一下把高度撑大。改成直接算位置后截图 `evidence/2026-12-12-sidebar-badge-fixed.png`：红点 16 高 |
| Mac 截屏认不认“不采集这个窗口” | 不认 | 0.1.28 时用户 Win 控制 Mac 的截图里看得到 Mac 上的蓝色提示条（设了 `NSWindowSharingNone`）。Mac 防窥不能用盖窗口的做法 |

还没验：
- Mac 控制别人时的光标延迟：0.1.24 起在 Mac 上关了垂直同步，用户之后没再提，没有单独确认。
- Mac 防窥模式（要换做法）；Mac 锁屏时能否远程输密码解锁。

### 这一轮踩的坑

- `security -i` 一行超过约 4096 字节会被截断，剩下的部分被当成下一条命令。出错信息里还会带出机密，所以报错改成只写字节数。
- 同步脚本把 `upstream/sunshine` 子模块整个打包过去了，弄坏了 Mac 上的子模块检出，只好重新克隆。现在同步时不带子模块本身。
- 系统隐私授权（TCC）的几点：
  - 临时签名的程序，授权只认那一版的指纹；
  - 授权库记的是推流程序自己的包标识 `com.onedesk.host`；
  - 进程运行中打开开关，这个进程里查到的结果不变，要另起进程才查得到。
- 被控端是 Mac 时，控制窗口里的光标一直是箭头，不随 Mac 那边变成文字竖线等形状：这是换来跟手的代价。只升级 Mac、不升级控制端时看不到光标，按 Ctrl+Alt+Shift+C 可显示。
- Mac 上 QML 的 `font.family` 设成空字符串时，Qt 会退到一种数字很宽的字体；不设或用 `.AppleSystemUIFont` 都正常。
