---
group: 需求
num: 004
title: 内部代号改名为 meridiandesk
summary: 程序文件、系统服务、数据文件夹、Mac 后台登记名、设备间协议等内部名字从工作代号 onedesk 改成 meridiandesk；从 0.1.33 及以前升级时自动迁移，不用重新登录、配对；新旧版本电脑能互连。
order: 1
---

## 分流

- 类型：迭代。规模：大。会改对外接口名（设备间协议、本机接口），还要迁移已装电脑上的存量数据（数据文件夹、钥匙串、设置文件、注册表、防火墙规则）。
- 自动化模式开着：单向门按推荐先做，记进「待复核」；上线照样等用户确认。
- 用户原话（2026-12-12）：
  - “我已经改名了为什么还是onedesk”，选了“程序里也全改名”；
  - 三个问题答的都是推荐项：
    - 新代号用 `meridiandesk`；
    - Mac 包标识不改；
    - 设备间协议改名，新旧两个名字都认。

```mermaid
flowchart LR
  A["装着 0.1.33 及以前"]:::start --> B["在设置里更新到 0.1.34"]:::step
  B --> C["安装包卸旧装新<br/>服务、开机自启、注册表换成新名字"]:::step
  C --> D["组网服务第一次启动<br/>把旧数据文件夹整个搬到新名字下"]:::step
  D --> E["主界面第一次启动<br/>旧设置文件抄一份到新位置"]:::step
  E --> F["登录、配对、总是允许都还在"]:::gate
```

## 新旧名字对照（R-401）

| 东西 | 0.1.33 及以前 | 0.1.34 起 |
|---|---|---|
| 程序文件（Win） | `onedesk.exe`、`onedesk-svc.exe`、`onedesk-host.exe` | `meridiandesk.exe`、`meridiandesk-svc.exe`、`meridiandesk-host.exe` |
| 程序文件（Mac） | `Contents/MacOS/onedesk-svc`、推流程序里的 `onedesk-host` | `meridiandesk-svc`、`meridiandesk-host` |
| Win 系统服务 | `onedesk`（显示名“一体远控”） | `MeridianDesk`（显示名 Meridian Desk） |
| 数据文件夹 | `C:\ProgramData\onedesk`、`/Library/Application Support/onedesk` | `C:\ProgramData\Meridian Desk`、`/Library/Application Support/Meridian Desk` |
| 注册表 | `HKLM\SOFTWARE\OneDesk`，开机自启值 `onedesk-agent` | `HKLM\SOFTWARE\MeridianDesk`，`meridiandesk-agent` |
| Win 虚拟网卡 | `onedesk` | `MeridianDesk` |
| Win 防火墙规则 | `onedesk-*` | `meridiandesk-*` |
| Mac pf 锚点 | `com.apple/onedesk` | `com.apple/meridiandesk` |
| Mac 后台登记名 | `com.onedesk.svc`、`com.onedesk.agent`、`com.onedesk.host` | `com.meridiandesk.svc`、`.agent`、`.host` |
| Mac 钥匙串条目 | 服务 `onedesk-stream-identity`，账户 `onedesk` | `meridiandesk-stream-identity`，`meridiandesk` |
| 主界面设置文件 | 组织名、应用名 `onedesk` | `meridiandesk` |
| 本机管道 / 套接字 | `\\.\pipe\onedesk`、`/var/run/onedesk.sock` 等 | `meridiandesk` 开头 |
| 协议包名 | `onedesk.peer.v1`、`onedesk.ipc.v1`、`onedesk.hostctl.v1` | `meridiandesk.*.v1` |
| 代码 | Go 模块 `onedesk/svc`、C++ 命名空间 `onedesk::`、环境变量 `ONEDESK_*` | `meridiandesk/svc`、`meridiandesk::`、`MERIDIANDESK_*` |
| 安装包文件名 | `dist/onedesk-<版本>-win-x64.msi` | `dist/Meridian-Desk-<版本>-win-x64.msi` |

**不改的（R-405）：**

- Mac 包标识 `com.onedesk.meridian`、`com.onedesk.host` 和安装包标识 `com.onedesk.meridian.pkg`。用户定的：一改，屏幕录制、辅助功能就要重新授权。
- 发布证书主题 `OneDesk Release`：Windows 安装时“已验证的发布者”就显示它。换证书等于换发布密钥，装着旧版本的电脑会验不了新版本的更新签名，所以不改。要改得另做一次“密钥轮换”。
- MSI 升级码：改了新旧版本会并排装两份。
- GitHub 上的分叉仓库分支名 `onedesk`、分叉里已经推上去的历史提交（标题和补丁文件里的 `onedesk:` 标记）。改写历史要强推。
- tailscale 分叉补丁里的注释标记、`experiments/` 里的实验代码、`specs/` 和 `docs/adr/` 里的历史记录。
- 用户电脑上的环境变量 `ONEDESK_RELEASE_READ_TOKEN`（`tools/release/save_token.ps1` 写的）。
- 发布私钥的位置 `%USERPROFILE%\onedesk-release\onedesk-release.pfx`（`tools/release/release_key.py`）。第一次改名时脚本把它也改了，发布时找不到私钥（2026-12-12 用户发布 0.1.34 时报错），已改回。

## 需求

- **R-402 Windows 升级不丢东西。**从 0.1.33 及以前在设置里更新（或手动装新包）后：
  1. 安装包先卸旧版。旧服务、旧开机自启值、旧注册表键、旧快捷方式由旧版的卸载删掉（MajorUpgrade 排在 InstallInitialize 之后）。
  2. 新版的安装位置、开机自启选择沿用旧版：新注册表键没有时读旧键 `SOFTWARE\OneDesk`，旧服务 `onedesk` 的程序路径也认（`packaging/win/install_paths.cpp`、`installer_ui.cpp`）。
  3. 组网服务第一次启动时，新数据文件夹不存在、旧的在，就把旧文件夹整个改名过去（`cmd/meridiandesk-svc/main.go` `migrateDir`）。设置、组网身份、iPhone 配对、连接记录都跟着走。改名失败这次先用旧文件夹，下次启动再搬。
  4. 第一次落实防火墙规则时，删掉旧名字的规则（`guard.LegacyRules`）。
  5. 启动时顺手清旧网卡名下残留的 DNS 和路由。
- **R-403 Mac 升级不丢东西。**
  1. 新安装包的安装前脚本先用旧组网服务自己的 `uninstall` 卸下旧登记，再删剩下的旧 plist、旧程序文件。旧程序文件留在 .app 里会让签名校验失败。
  2. 数据文件夹同 R-402 第 3 条。
  3. 推流身份（System 钥匙串）新名字下没有时，读旧名字下的那份并抄到新名字下。旧条目不删。
  4. 第一次落实规则时清空旧 pf 锚点。
- **R-404 新旧版本能互连。**
  - 设备间协议服务端两个名字都接。
  - 客户端先用新名字；对方回 Unimplemented 时换旧名字重调，并记住这条连接只用旧名字。流在第一次收回复时发现、重开、重发请求（`node/peername.go`）。
  - 公网直连的方法白名单把旧名字换算成新名字再查。
  - 本机接口和推流控制接口只在同一台电脑、同一版本的程序之间用，直接改名。
- **R-406 主界面设置跟着走。**主界面第一次启动时，新设置文件不存在、旧的在，就抄一份（`meridiandeskui.cpp` `adoptLegacyNames`）。抄的内容含推流客户端证书：换了它，被控端的“总是允许”就认不出这台电脑。

## 测试计划

| 编号 | 怎么验 | 结果 |
|---|---|---|
| T-R402-1 | `go test ./cmd/meridiandesk-svc -run MigrateDir`：旧目录搬过去、新目录已有不覆盖、新装不建 | 通过 |
| T-R402-3 | `go test ./guard -run LegacyRules`：旧规则名一一对应 | 通过 |
| T-R403-2 | Mac 上 `go test ./pairing -run Legacy`：旧名字写一份推流身份，新版本读得到、抄到新名字下 | 在 Mac 上跑 |
| T-R404-1 | `go test ./node -run PeerNewClientOldServer`：新版本连只认旧名字的旧版本，一问一答和流（含流先于一问一答）都通 | 通过 |
| T-R404-2 | `go test ./node -run PeerOldClientNewServer`：旧版本只用旧名字调新版本 | 通过 |
| T-R404-3 | `go test ./node -run PeerMethodNormalizes`：公网直连白名单认旧名字 | 通过 |
| 全量 | `python tools/test.py`（验收测试全套，驱动层已换新名字） | 见 evidence |
| 真机 | 用户的 Win（0.1.33）和 Mac（0.1.32/0.1.33）在设置里更新到 0.1.34：不用重新登录、设备列表和配对都在、互相能控制、任务管理器里是 meridiandesk 开头的程序 | 待用户装 |

## 待复核（自动化模式下按推荐先做的，单向门在前）

- **【单向门】设备间协议包名改成 `meridiandesk.peer.v1`，服务端两个名字都接、客户端自动退回旧名字。**所有电脑都升到 0.1.34 以后，可以删掉旧名字那一套（`node/peername.go`），删之前要确认没有旧版本在用。
- **【单向门】本机接口 `meridiandesk.ipc.v1`、推流控制接口 `meridiandesk.hostctl.v1` 直接改名，不留旧名字**：两端总在同一个安装包里，一起升级。
- **【单向门】数据文件夹叫 `Meridian Desk`（带空格）**：和安装文件夹一致，用户在资源管理器里认得出。
- 发布证书主题 `OneDesk Release` 不改（理由见 R-405），这是升级后唯一还能在界面上看到 OneDesk 的地方：Windows 安装时的“已验证的发布者”。要改需要另做发布密钥轮换。
- 已锁定的验收测试 `tests/acceptance/test_single_window.py` 还在设旧环境变量 `ONEDESK_IPC`、`ONEDESK_START_VIEW`。没改那份测试，主界面暂时也认这两个旧名字（`adoptLegacyNames`）；用户同意改测试后删掉这几行。
- 验收测试的驱动层（`driver.py`、`live.py`、`fakenet.py`）跟着换了新名字：它们是接真实组件的适配层，不是锁定的测试用例本身。
- 分叉里加了一个改名提交（moonlight-qt 补丁 0018、sunshine 补丁 0007），不改写旧提交，所以旧补丁文件里仍是 `onedesk:` 标记。`tools/check/upstream_patches.py` 两种标记都认。
- 升级后旧的设置文件、Mac 钥匙串旧条目留着没删：几 KB，留着能在抄写失败时重试。
- **【2026-12-12 修，0.1.35】升级后旧程序没被结束**：0.1.34 的安装包只结束新名字的程序，组网服务启动时也只结束新名字的推流进程，0.1.33 留下的 `onedesk-host.exe`、`onedesk.exe` 接着跑。旧推流进程占着端口，用户 Win 控制 Win 时有画面、鼠标键盘不动；旧程序还占着数据文件夹里的文件，数据目录搬不动（本机日志 `rename … Access is denied`，先退回用旧目录）。改成安装包和组网服务都结束旧名字的这两个程序（`tools/build/package_win.py` `LEGACY_COMPONENTS`、`host_windows.go` `legacyHostExe`）。教训：改名时“按名字找进程”的地方也要带上旧名字。
- **【2026-12-12 修，0.1.35】后台模式没设 reducedMotion**：发送浮窗的展开动画按它开关，后台模式的界面引擎原来没给，日志里报 `FileDropPad.qml:36: ReferenceError`（`src/app/meridiandeskui.cpp` `systemReducedMotion`）。和改名无关，查日志时顺带发现。
- **【2026-12-12 修，0.1.36】开着防窥时 Win 控制 Win 鼠标不动（键盘能用）**：和改名无关，是 0.1.28 带进来的。`PrivacyCover.qml` 里 Mac 用的属性 `_q_macAlwaysShowToolWindow` 被插进了 `flags:` 两行之间，下一行的 `| Qt.WindowTransparentForInput` 接到了这个属性上，防窥窗口没有“输入穿透”，满屏盖着把鼠标全挡住；Mac 不显示防窥画面，所以 Win 控制 Mac 正常。0.1.34 的“旧程序没结束”推测是错的（用户那台电脑上没有旧程序）。定位靠用户关防窥对照：关了能用、开了不能用。验证：同样的旗标分别建窗口读扩展样式，旧写法 `WS_EX_TRANSPARENT` 无、改后有。加了检查 `tools/check/qml_imports.py`：写完的属性声明下一行以 `|`、`&&`、`+` 续行时报错，对旧文件报出这一处。
- **【2026-12-12 修，0.1.37】Mac 0.1.35、0.1.36 查更新一律 401**：这两次从 Win 的 PowerShell 用管道经 SSH 把令牌传给 Mac 打包，PowerShell 在令牌前加了 UTF-8 BOM（`EF BB BF`），编进程序的是“BOM + 令牌”，GitHub 拒绝。0.1.34 不经 PowerShell，没问题；Win 包直接读环境变量，也没问题。查法：Mac 服务日志 `读最新发布 401`，同一个令牌在 Mac 上用 curl 读是 200；扫程序里令牌前后的字节，0.1.35 前面多了 BOM。修：`tools/build/stamp.py` `update_token()` 去掉 BOM 和空白，格式不对就停下不打包。装着 0.1.35/0.1.36 的 Mac 要手动装一次 0.1.37。
