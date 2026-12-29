<div align="center">

<img src="./src/ui/meridian.svg" alt="" width="120">

# Meridian Desk（一体远控）

**下载一个软件，每台电脑既能控制别人，也能被控制。**

一款 Windows 和 macOS 都能用的远程控制软件。它把三个开源项目合成一个安装包：
Tailscale 负责组网，Sunshine 负责推送屏幕画面，Moonlight 负责查看和操作。
三个项目不用分别安装和配置，也不用装 RustDesk。
给家人朋友、小团队用：帮对方看电脑时，不用先研究端口转发。

<br>

![Windows](https://img.shields.io/badge/Windows-10%20%2F%2011%20x64-0078D4?style=flat&logo=windows&logoColor=white)
![macOS](https://img.shields.io/badge/macOS-Apple%20芯片-000000?style=flat&logo=apple&logoColor=white)
![Go](https://img.shields.io/badge/Go-1.27-00ADD8?style=flat&logo=go&logoColor=white)
![C++](https://img.shields.io/badge/C%2B%2B-23-00599C?style=flat&logo=cplusplus&logoColor=white)
![Qt](https://img.shields.io/badge/Qt-6.11%20QML-41CD52?style=flat&logo=qt&logoColor=white)
![Version](https://img.shields.io/badge/version-0.1.57-blue?style=flat)
![License](https://img.shields.io/badge/license-GPL--3.0-lightgrey?style=flat)

<br>

[概览](#-概览) · [截图](#-截图) · [功能](#-功能) · [下载](#-下载) · [工作原理](#-工作原理) · [目录结构](#-目录结构) · [从源码构建](#-从源码构建) · [测试](#-测试) · [进度](#-进度)

[English](./README.md) · **简体中文**

<br>

<picture><source media="(prefers-color-scheme: dark)" srcset="./docs/images/devices-dark.png"><img src="./docs/images/devices-light.png" alt="设备列表：每台电脑是直连、中继还是离线" width="860"></picture>

</div>

---

## 📌 概览

平常要远程帮家人看电脑，得装三个软件、登三个账号、照着一页说明配置：
先用组网软件让两台电脑互相连得上，再在对方电脑装推流程序，最后在自己电脑装控制端。
Meridian Desk 把三样东西从源码编进一个软件，只登录一次。

- **装一次，两种身份**：每台电脑都能控制别人，也能被控制。能不能被控制，由侧栏的「允许被控」一个开关决定。
- **用 Tailscale 账号登录**：同一个账号下的电脑自动互相找到、自动配对，不用输 PIN，也不用记 IP 地址。
- **分享给别的账号**：把一台电脑分享给别人；对方第一次连过来时，由电脑前的人决定允许还是拒绝。
- **没有账号也能连**：网络有公网 IPv6 时，用连接码加 PIN 直接连到对方电脑，不经过 Tailscale。

---

## 🖼 截图

界面跟随系统的浅色、深色。图里的电脑和文件都是示例。

<table>
<tr>
<td width="50%" valign="top"><img src="./docs/images/control-center.png" alt="控制中心菜单"><br><b>控制中心</b>：在远程窗口的标题栏上，画质、显示器、显示缩放、文件传输、全屏、断开都在这里</td>
<td width="50%" valign="top"><img src="./docs/images/file-transfer.png" alt="文件传输窗口"><br><b>文件传输</b>：左边本机、右边对方，能暂停和继续</td>
</tr>
<tr>
<td width="50%" valign="top"><picture><source media="(prefers-color-scheme: dark)" srcset="./docs/images/shares-dark.png"><img src="./docs/images/shares-light.png" alt="分享管理页"></picture><br><b>分享管理</b>：邀请别人控制这台电脑，看谁连过</td>
<td width="50%" valign="top"><picture><source media="(prefers-color-scheme: dark)" srcset="./docs/images/settings-dark.png"><img src="./docs/images/settings-light.png" alt="本机设置页"></picture><br><b>本机设置</b>：允许被控、防止休眠、防窥模式、默认画质</td>
</tr>
</table>

---

## ✨ 功能

**连接**
- 软件里直接登录 Tailscale，浏览器登录期间软件里有自己的等待页
- 设备列表：直连、中继（带延迟）或正在建立直连、离线时显示最后在线时间、版本不兼容时提醒
- 分享管理：把电脑分享给别的账号，看谁连过，随时收回
- 在软件里改电脑名，同步到 Tailscale
- 检测到代理软件的虚拟网卡（Clash 的 TUN 模式等）时提醒，并给出绕开的办法
- Mac 开着全隧道 VPN 时，连接改走 Wi-Fi 或网线，仍然能直连
- 连接到哪一步都能取消
- iPhone：用官方 Moonlight 输 PIN 配对

**控制中**
- 低延迟串流，画质跟随被控电脑的屏幕分辨率
- 切换被控电脑的多个显示器，调它的显示缩放，断开后自动改回去
- 剪贴板双向同步，图片也行
- 远程窗口标题栏上有「控制中心」；「文件传输」窗口左边本机、右边对方，两个方向传文件和文件夹
- Windows 和 Mac 互控时对调 Ctrl 和 Command，复制粘贴照常用；控制 Mac 时 Caps Lock 切换 Mac 的输入法
- Alt+Tab 等系统快捷键跟着鼠标走：鼠标在远程画面上归对方电脑，移到工具条上归自己的电脑
- 全屏时的工具条可以沿屏幕顶边左右拖，位置会记住

**被控的电脑上**
- 「允许被控」开关，关掉后当前的控制立即结束
- 被控电脑上的软件确认之后才开始推画面（准入状态机，做过穷举模型检查）
- 开始推画面前先叫醒屏幕，屏幕睡着也能连上
- Windows 停在登录界面、锁屏时也能连；开机自启
- Windows 防窥模式：本机屏幕盖上满屏代码的「AI 操作中」画面，控制的人看到的还是真实桌面
- 允许被控期间电脑不睡眠
- 串流不可用时，用兜底远程桌面（RDP / VNC，Windows 控制 Mac 有内置 VNC 查看器）

**稳定运行**
- 推流进程崩溃会被自动拉起，也能远程重启
- 换网络后自动重连
- 组网登录快过期时提醒
- 在设置里一键更新（安装包有签名），更新后不用重新登录

---

## 📦 下载

按电脑选一个，点了直接下载最新版（发布仓库是私有的，要先登录有权限的 GitHub 账号）：

| 电脑 | 下载 | 要求 |
|---|---|---|
| Windows | [Meridian-Desk-win-x64.msi](https://github.com/Rickiesmr/meridian-desk-releases/releases/latest/download/Meridian-Desk-win-x64.msi) | Windows 10 / 11，64 位 |
| Mac | [Meridian-Desk-mac-arm64.dmg](https://github.com/Rickiesmr/meridian-desk-releases/releases/latest/download/Meridian-Desk-mac-arm64.dmg) | M 系列芯片，macOS 14.4 或更高 |

历史版本和更新说明在[发布页](https://github.com/Rickiesmr/meridian-desk-releases/releases)。装好以后在本机设置里就能更新，不用再来下载。

---

## 🔁 工作原理

每台电脑上有三个进程。组网服务是权限、会话和本机数据唯一的主人。

```
 你的电脑                                                 对方电脑
 ────────                                                 ────────
 meridiandesk（主界面，Moonlight 分叉）                          meridiandesk --agent（后台模式）
   │  ipc.Connect                                           ▲ 弹出允许询问、确认会话
   ▼                                                        │
 meridiandesk-svc（Go，内嵌 tailscaled）── peer.RequestControl ──► meridiandesk-svc
                                       经组网                  │ WhoIs 认人 → 准入状态机
                                                               │ 发一次性放行码
   ◄──────────── 画面 / 键鼠（Moonlight 协议）───────────────── meridiandesk-host（Sunshine 分叉）
                                                                 每次开流调
                                                                 hostctl.AuthorizeStream
```

- **`meridiandesk-svc`**：组网服务。Windows 上是系统服务（SYSTEM），Mac 上是 LaunchDaemon（root）。内嵌 `tailscaled`，在组网上跑设备间协议，决定谁能连进来。
- **`meridiandesk-host`**：推流进程，Sunshine 的分叉。自己的软件之间不再用 PIN 配对，每次开流都向组网服务要授权。
- **`meridiandesk`**：主界面，moonlight-qt 的分叉，界面用 QML 重写。关掉窗口后以后台模式常驻，负责弹出允许询问、替控制端读写文件。
- 接口契约在 `src/protocol/`：`peer.proto`（设备之间）、`ipc.proto`（主界面 ↔ 组网服务）、`hostctl.proto`（推流进程 ↔ 组网服务）。

设计文档：[`specs/001-一体化远控/design.md`](specs/001-一体化远控/design.md)；架构决策：[`docs/adr/`](docs/adr/)。

---

## 📁 目录结构

| 路径 | 内容 |
|---|---|
| `src/svc/` | 组网服务（Go）：准入、会话、守护、本机设置、设备间协议 |
| `src/host/` | 编进 Sunshine 分叉的代码：开流授权、叫醒屏幕、Mac 专用部分 |
| `src/app/`、`src/ui/` | 建在 moonlight-qt 上的软件本体：C++ 数据模型和 QML 界面 |
| `src/protocol/` | Protobuf 接口契约和错误码 |
| `upstream/` | tailscale、sunshine、moonlight-qt 三个分叉（git 子模块），每个补丁登记在 `upstream/PATCHES.md` |
| `packaging/` | Windows MSI（WiX）和 macOS pkg 的打包材料 |
| `tools/build/` | 构建和打包脚本 |
| `tools/check/` | 按工程规范自动检查的脚本 |
| `tests/acceptance/` | 验收测试，先照需求写好，再写代码 |
| `specs/` | 每个需求一个文件夹：需求、设计、真机实测证据 |
| `docs/` | 演进路线、术语表、设计系统、工程规范、架构决策 |

---

## 🚀 从源码构建

> [!NOTE]
> 三个分叉是私有子模块。没有权限时，`tools/build/mac_upstreams.sh` 会拉官方基线标签，再打上
> `upstream/patches/` 里的补丁副本，得到的代码相同。

**Windows**：主界面用 Visual Studio 2022（MSVC），Sunshine 用 MSYS2 UCRT64，另需 Go 1.27、Python 3.12、WiX。

```powershell
cmd /c tools\build\moonlight.cmd                      # 主界面（qmake + MSVC）
$env:MSYSTEM='UCRT64'; C:\msys64\usr\bin\bash.exe -lc "bash tools/build/sunshine.sh"
python tools/build/package_win.py                     # → dist/Meridian-Desk-<版本>-win-x64.msi
```

签名用环境变量 `MERIDIANDESK_SIGN_THUMBPRINT` 指定的证书。详细步骤、发布证书和更新清单见 [`docs/system/runbook.md`](docs/system/runbook.md)。

**macOS**（只支持 Apple 芯片）：用 Homebrew 装 `go cmake ninja qt protobuf …`。CMake 要 3.x，4.x 编不了 Sunshine 自带的 Boost。

```bash
tools/build/mac_upstreams.sh
MERIDIANDESK_CMAKE=/path/to/cmake3 tools/build/package_mac.sh   # → dist/Meridian-Desk-<版本>-mac-arm64.pkg
```

只编组网服务和 tailscaled（改服务时快速迭代用）：

```bash
cd src/svc && go build -o ../../build/ ./cmd/meridiandesk-svc
cd upstream/tailscale && go build -o ../../build/ ./cmd/tailscaled
```

---

## 🧪 测试

```bash
python tools/test.py            # 检查脚本 → 协议契约 → gofmt / vet / go test → 验收测试
python tests/acceptance/run.py  # 只跑验收测试
```

- 验收测试照需求写，写代码前就锁定。每个业务动作经 `tests/acceptance/driver.py`，用真的组网服务配假组网来跑。
- 准入状态机有穷举模型检查（`specs/001-一体化远控/verification/`），覆盖断网、进程崩溃、收回分享、锁屏再解锁、注销等情况。
- 说“做完了”要有真机证据：每个需求记在 `specs/NNN-*/evidence.md`，截图和日志放在 `evidence/`。

---

## 🗺 进度

版本 **0.1.57**：Windows 和 macOS（Apple 芯片）已经能互相控制，都在真机上测过。

- [x] Windows MSI，带自己的安装界面：能装到任意磁盘，覆盖升级后不用重新登录
- [x] macOS pkg，带屏幕录制和辅助功能授权引导
- [x] 跨系统键盘（Ctrl / Command 对调、Caps Lock 切换输入法）、剪贴板、文件传输
- [ ] macOS 防窥模式：macOS 截屏不认 `NSWindowSharingNone`，要换做法
- [ ] 在真机上验证：Mac 锁屏时远程输密码解锁
- [ ] 在干净的 Windows 电脑上验证可选自启和卸载
- [ ] macOS 的 Developer ID 签名和公证

---

## 📄 许可证

GPL-3.0，沿用 [Sunshine](https://github.com/LizardByte/Sunshine) 和 [Moonlight](https://github.com/moonlight-stream/moonlight-qt) 的许可证。
[Tailscale](https://github.com/tailscale/tailscale) 是 BSD-3-Clause。Meridian Desk 是独立项目，和以上项目没有隶属关系。
