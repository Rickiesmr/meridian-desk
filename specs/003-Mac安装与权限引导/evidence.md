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
