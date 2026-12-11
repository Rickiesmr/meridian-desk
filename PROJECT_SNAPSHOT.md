# Pr_RemoteControl · 上下文快照
> 最后更新：2026-12-11 ｜ 更新者：Claude

<!-- 写给完全没有上下文的 AI：自包含、可直接照做。写事实和现状，不写流水账，过时内容直接改掉。
     中文，200 行内。不写密码、API Key、Token、个人隐私信息；需要时只写“放在哪个文件 / 环境变量名”。 -->

## 1. 项目是什么
Meridian Desk（原工作名“一体远控”，代码名 `onedesk`）：把 Tailscale（组网）、Sunshine（被控端推流）、Moonlight（控制端）三个开源项目源码级合并成一个 Win + Mac 桌面软件，每台电脑既能控制也能被控，供家人朋友使用。当前需求 001 在 devflow 第 5 步：K-01～K-11、K-13 已有单机成果，K-12 已打出 Windows 0.1.0 签名包，真机验收仍在进行。需求 002（Windows 安装与品牌体验）待核验。

## 2. 技术栈与运行
- 技术栈已确认（2026-12-08 系统层卡口）（`docs/adr/0001-技术栈.md`）：单仓多组件，`upstream/` 放三个上游分叉（git 子模块），`src/` 放自写代码，各用原生工具链从源码构建、打成一个安装包。
  - 组网服务 onedesk-svc：Go，tailscaled v1.106.4 源码 + 守护 + 设备间协议；Win 系统服务（wintun.dll），Mac LaunchDaemon（utun）。
  - 推流进程 onedesk-host：Sunshine 分叉 v2026.914.233613，C++23，CMake；Windows 只能用 MSYS2 MinGW。
  - 主界面 onedesk：moonlight-qt 分叉 v6.2.0，Qt 6.11 QML，qmake；Windows 只能用 MSVC。
- 打 Win 安装包：`python tools/build/package_win.py [--allow-missing-wintun]`（先编主界面和推流程序；步骤、发布证书、更新清单见 `docs/system/runbook.md`）。
- 测试命令：`python tools/test.py`（检查脚本违规演示 → 全部检查 → 协议契约 `tools/proto.py` → gofmt/vet/go test → 验收测试）；需 `PYTHONIOENCODING=utf-8`。`--strict` 时验收“待实现”也算失败（第 5 步完成标准）。
- 验收测试：`python tests/acceptance/run.py`（默认“待实现”不算失败）；`--expect-red` 是第 2 步卡口：每条红在“还没实现”+ 干跑（动作返回占位值、断言不中断）查测试代码自己的错。
- 组网服务：`cd src/svc && go build -o ../../build/ ./cmd/onedesk-svc`；tailscaled：`cd upstream/tailscale && go build -o ../../build/ ./cmd/tailscaled`。
- 环境变量：`ONEDESK_DATA_DIR`（开发和测试时把服务数据目录改到别处）。
- 本机工具链（2026-12-08 代装，用户已逐个确认）：Go 1.27.4（`C:\Program Files\Go`）；Qt 6.11.3 msvc2022_64（`C:\Qt\6.11.3\msvc2022_64`，含 qtshadertools，用 scratchpad 的 qt_fetch.py 从官方仓库按 sha1 校验下载，因为 aqtinstall 不认 6.11 布局）；MSYS2（`C:\msys64`，UCRT64：gcc 16.2、cmake 4.5.1、ninja、boost、qt6-static 等 Sunshine 依赖，已装好）；.NET SDK 9.0.321（Sunshine 配置要用）；VS 2026 Community C++ 桌面工作负载（MSVC 14.50 + Windows SDK 10.0.26100，已装好；命令行编译前先跑 `VC\Auxiliary\Build\vcvars64.bat`）。协议工具（2026-12-08 装）：buf 1.76.0、protoc 36.2（winget，装在 `%LOCALAPPDATA%\Microsoft\WinGet\Packages` 下，新终端才进 PATH，`tools/proto.py` 会自己找）；protoc-gen-go v1.36.12、protoc-gen-go-grpc v1.6.2（`go install`，在 `~/go/bin`）。C++ 的 gRPC（2026-12-09 装，用户经飞书同意）：Qt 6.11.3 的 qtgrpc 模块（官方源 sha1 校验，已并进 `C:\Qt\6.11.3\msvc2022_64`）、MSYS2 `mingw-w64-ucrt-x86_64-qt6-grpc` 6.12.1（只用它的 qtprotobufgen / qtgrpcgen）和 `mingw-w64-ucrt-x86_64-grpc` 1.85（E10 试过不能用，是 qt6-grpc 的依赖，留着）。另有 Python 3.12、git 2.52、Node v26、Docker 29、RTX 5080、Java 25。Mac 版用 GitHub 私有仓库 + Actions 构建（D-S2-7）。

## 3. 目录结构与关键文件
- `AGENTS.md`：给没装 devflow 插件的 AI 看的流程精简版。
- `.devflow/state.json`：devflow 状态（当前需求、步骤、卡口、test_cmd、deferred）。
- `specs/001-一体化远控/prototype/index.html`：3a 可点击原型（演示开关切平台、深浅色、列表三态、各种事件）。本机预览：在该目录 `python -m http.server 8790`。
- `specs/001-一体化远控/spec.md`：需求说明（R-001～R-019、已定决定 D-01～D-08、待确认 Q9～Q13、待实验验证项）。
- `docs/system/roadmap.md`：演进路线和单向门；`docs/system/glossary.md`：术语表。
- `docs/adr/0001-技术栈.md`：技术栈、上游合并方式、实验 E1～E7。
- `docs/standards/`：12 份工程规范（注释、上游分叉、测试、UI、前端、后端、接口与协议、本机数据与配置、组件、功能设计、提交与发布、打包安装更新），各规范里的检查脚本在 `tools/check/`（`all.py` 跑全部，`test_checks.py` 是违规演示，`commit_msg.py` 作 commit-msg 钩子）。
- `src/svc/`：组网服务 Go 模块 `onedesk/svc`——`cmd/onedesk-svc/main.go` 入口，`daemon/` R-009 守护（`policy.go` 重启决策、`supervisor.go` 拉起 / 等退出 / 远程重启；各平台怎么拉起在 `cmd/onedesk-svc/host_*.go`，测试构建拉占位进程 `onedesk-svc fakehost`），`config/store.go` 带 schema_version 的设置文件，`logx/` JSON 日志 10 MB 轮转，`timing/` 时间常数，`admission/` 准入状态机（纯函数式 `Machine.Handle(事件) []动作`，不碰网络和时钟；`events.go` 事件和动作，`machine_test.go` 单元测试）。`clock/` 时钟（真 / 假），`net/` 组网接口（`net/fakenet` 只在 build tag fakenet 的测试构建里），`node/` 把各模块接成一台电脑上的组网服务（peer、ipc、hostctl 服务端，发现设备，执行准入动作），`guard/` 防睡眠、防火墙、Mac 等待登录、权限清单和控制台状态（普通桌面 / 锁屏 / 登录界面；规则是纯函数，系统相关的藏在 `guard.System` 接口后，`system_windows.go` / `system_darwin.go` 各一份），`plistx/` 读 XML plist，`peercache/` 对端缓存 `peers.json`（离线的电脑、FileVault、上次在线），`node/local.go` 本机调用方校验（只认控制台会话里登记的主界面程序；对端身份由 `cmd/onedesk-svc/localcreds_*.go` 从命名管道 / Unix 套接字取），`cmd/onedesk-svc/service_*.go` 系统服务注册（`onedesk-svc install / uninstall`），`cmd/testproxy` 测试用 JSON↔gRPC 转发。`update/` 自动更新（验签过名的清单、防降级、同句柄校验后安装），`about/` 关于和第三方组件表 `third_party.json`（打包脚本也用它拷许可证原文）。
- `tests/acceptance/`：验收测试 54 条（unittest，已锁定）+ 第 5 步补的并发测试 `test_concurrency.py`（T-C4-1～3）。`driver.py` 是业务动作层，已接的动作走 `live.py`（真组网服务 + 假组网 `fakenet.py`），没接的 `return pending(...)`；文件头写了给驱动层的约定（新电脑默认状态、假时钟测时长、Attempt 是活的、用例不许 try/except）。`run.py` 是运行器。
- `experiments/E5/`：实验 E5（免 PIN 推流授权）的补丁（`patches/`，已从子模块撤下）、假授权桩 `onedesk_e5.h`、脚本 `run_e5.py`（起实验版 Sunshine 端口 49989，Moonlight 用便携目录）、结果 `result.md`。
- `upstream/`：tailscale、sunshine、moonlight-qt 子模块（浅克隆，固定在基线标签），`upstream/PATCHES.md` 基线和补丁登记。
- `specs/001-一体化远控/design.md`：第 3 步设计（进程分工、组件、本机数据、接口、安全、提示条判定规则、备选方案、风险、评审记录、单向门 U-1～U-11、任务 K-01～K-12）。
- `src/protocol/`：契约——`peer.proto`（设备间协议，组网 TCP 47910）、`ipc.proto`（主界面 ↔ 组网服务）、`hostctl.proto`（推流进程 ↔ 组网服务）、`errors.md`（错误码和状态标签文字）。`buf.yaml`（lint 规则：标准规则 + 注释必填，豁免了共用请求 / 回复消息那几条，理由写在文件里）、`buf.gen.yaml`（生成 Go 代码到 `src/svc/protocol/{peerpb,ipcpb,hostctlpb}`，改了契约要在 `src/protocol` 下跑 `buf generate` 并提交生成文件）。C++ 两端的生成第 5 步再加。
- `docs/system/data-dictionary.md`：本机数据文件字段登记（settings / trust / history / peers / ui）；`docs/system/risk-register.md`：风险登记 RK-01～RK-11。`.github/workflows/ci.yml`：Win + Mac 跑测试、编组网服务和 tailscaled（已全绿）。
- `docs/system/design-system.md` + `docs/system/design-system/`（samples.html 三个苹果系风格样张、styleguide.html 样式页、tokens.json 深浅令牌和动效）。
- `.devflow/review.json`：核验台阶段计划；`docs/site/index.html`：生成的集合页面（核验台）。
- `.gitignore`：已忽略 devflow 本机临时文件和 `**/site/vendor/`。
- git 仓库：main 分支，远程 origin = GitHub 私有仓库 Rickiesmr/meridian-desk；提交作者用 GitHub noreply 邮箱（只在本仓库配置）。`.gitattributes` 统一 LF。

## 4. 架构与数据流
详见 `specs/001-一体化远控/design.md`。三个进程：组网服务 `onedesk-svc`（Go，SYSTEM / root，内嵌 tailscaled，授权、会话、本机数据的唯一主人）；推流进程 `onedesk-host`（Sunshine 分叉，每次开流调 `hostctl.AuthorizeStream`）；主界面 `onedesk`（moonlight-qt 分叉，关窗后以“后台模式”常驻画提示条、允许弹窗）。控制流程：主界面 `ipc.Connect`（报推流证书指纹）→ 本机组网服务 `peer.RequestControl` → 对方按 WhoIs 认人、走准入状态机 → 先让后台模式显示提示条 → 发一次性放行码 → 串流窗口带放行码开流，会话期间认（证书指纹，组网地址）；`RequestControl` 流贯穿会话，结束时发 `Ended`。

## 5. 当前进度
- 已完成：devflow 初始化（2026-12-07）。
- 卡口「需求」2026-12-07 已通过（Q9～Q13 回写为 D-09～D-13）。
- 卡口「系统层」2026-12-08 已通过（风格 A、Mac 用 GitHub Actions、AI 代装工具链）。
- S4 工程规范已写完（2026-12-08）。
- Windows 工具链已全部装好（2026-12-08）。
- S5 进行中（2026-12-08）：仓库结构、组网服务骨架（11 个单测全绿）、tailscaled v1.106.4 本机编通、检查脚本和违规演示、test_cmd、CI 文件已完成。
- 实验 E6 已验证（2026-12-08）：三个组件都能在本机从源码编通——主界面 `build/mlq/app/release/Moonlight.exe`（`tools/build/moonlight.cmd`），推流进程 `build/sunshine/sunshine.exe`（`tools/build/sunshine.sh`，从 PowerShell 启动 MSYS2），组网服务和 tailscaled 在 `build/`。
- S5 骨架完成（2026-12-08）：代码在 GitHub 私有仓库 Rickiesmr/meridian-desk（main 分支），CI 在 Windows 和 macOS 上全绿，Mac 版组网服务和 tailscaled 已能在 CI 编出。
- 第 2 步完成（2026-12-08）：验收测试 54 条（自动）+ 17 条实测用例写进 spec.md 测试计划；无上下文评审 32 条全部采纳；`run.py --expect-red` 全红且干跑无错；`tests_locked=true`。
- 卡口「原型」2026-12-08 已通过（Q17→D-14 版本号写应用版本，Q18→D-15 提示条顶部居中胶囊）。
- 第 3 步设计写完（2026-12-08）：design.md、三个 proto、errors.md、数据字典、术语表代码命名、风险登记；无上下文设计评审严重 6 / 一般 13 / 建议 9 全部改进文档。卡口「单向门」2026-12-08 14:11 通过（数据、单向门两阶段；Q19→D-16 刚登录 3 秒补出提示条，Q20→D-17 被非本人控制时禁用跳板）。state.step=4。
- 实验 E5 本机通过（2026-12-08）：7 条用例全符合设计；设计和 proto 已补：`Allowed` 带被控端推流证书、`ServerIdentity` 带 uniqueid、TLS 校验时未用放行码也放行非开流请求。
- 协议工具补齐（2026-12-08）：装 buf、protoc 和 Go 生成插件；契约补齐注释，lint、格式、生成代码是否最新接进 `tools/test.py` 和 CI；deferred 里的这一项清掉（C++ 生成留到第 5 步）。
- 第 4 步状态机验证完成（2026-12-08）：没装 TLA+，用 Python 显式状态穷举 `specs/001-一体化远控/verification/admission_model.py`（一条命令 `python specs/001-一体化远控/verification/run_all.py`，约 5 分钟、十几 GB 内存；项目 skill `.claude/skills/admission-model-check/`）。查出 3 个问题已改设计：F1 加“收尾中”状态 + `hostctl.Kicked`；F2 推流进程发现 `Commands` 流断开就断开全部客户端；F4 只认当前 request_id 的提示条回报。并发测试 T-C4-1～4 写进 spec.md。核验台「接口、安全与单向门」阶段因设计改动需重新核验。
- 第 5 步进行中（2026-12-08）：K-01 先写了准入状态机 `src/svc/admission/`，单元测试 21 条、覆盖率 93.8%。开工前一致性检查（严重 7 / 一般 15 / 建议 9）全部处理：状态机 3 处漏洞已改并同步模型（重跑通过）；用户在飞书确认 6 项设计改动（`peer.WatchStatus` 推送状态、契约补 FileVault / 控制端剪贴板 / 配对结果 / 重连提示条等字段、iPhone TLS 规则、已有会话再连接复用、K-01 改为 Win 控制 Mac 并加「验收驱动层架构」、切显示器只走 hostctl）。核验台第 1、4、5、6 阶段因改动退回待重新核验。
- K-01 自动验收打通（2026-12-09）：核验台 1～6 阶段已重新通过；验收驱动层接上真实组网服务（`tests/acceptance/live.py`、`fakenet.py`），T-R002-1、T-R005-1 变绿（其余 52 条仍待实现、0 失败）；把提示条回报去掉 T-R005-1 会变红，说明提示条闸门真起作用。
- K-01 发布构建接线（2026-12-09）：`src/svc/net/tsnode/` 内嵌 tailscaled（系统网卡，Win 网卡名 onedesk、Mac utun，UDP 41641）实现 `net.Tailnet`；本机通道 Win 命名管道 `\\.\pipe\onedesk`、`onedesk-host`（SDDL 限权），Mac `/var/run/onedesk.sock`、`onedesk-host.sock`（`cmd/onedesk-svc/local_*.go`）；`real.go` 首次启动生成 `install_id`，登录后在组网地址开 47910。Win、Mac 都能编过，还没在真机上跑（要管理员，且会和已装的官方 Tailscale 抢 41641）。
- 实验 E10 已通过（2026-12-09，`experiments/E10/result.md`）：主界面和推流进程都用 Qt 自带的 QtGrpc 连本机通道（`unix://onedesk`、`unix://onedesk-host`，Win 上即命名管道），设计不变；gRPC C++ 在 Win 上连不了命名管道和 AF_UNIX，不用。推流进程新增静态链 MSYS2 `qt6-static` 6.12.1（我们关了托盘，原本不链 Qt；不加 DLL，exe 变大），代码生成器取同版本 `qt6-grpc` 包（`QT_HOST_PATH=/ucrt64`）。
- K-01 推流授权挂钩（2026-12-09）：组网服务 `src/svc/pairing/` 生成推流服务端身份（RSA 2048 + uniqueid；Win DPAPI 机器范围 `stream-identity.bin`，Mac System 钥匙串），经 `hostctl.GetServerIdentity` 下发，`Allowed` 带证书。推流进程一侧 `src/host/`（QtGrpc hostctl 客户端，自建 QCoreApplication 线程；`onedesk_host.cmake` 编成静态库，Qt 私有链接免得 UNICODE 定义漏进 Sunshine）。Sunshine 补丁 `host-authorize-hook`（70da08e）。`tools/build/sunshine.sh` 已带上挂钩。冒烟：`python -X utf8 src/host/test/smoke.py`（hostctl 客户端）、`src/host/test/sunshine_smoke.py`（打补丁的 Sunshine，5 项全过）。
- 上游私有仓库（2026-12-09 用户确认建）：`Rickiesmr/meridian-desk-sunshine`、`meridian-desk-moonlight-qt`、`meridian-desk-tailscale`（私有，不用派生——公开仓库的派生只能公开），各存基线标签 + `onedesk` 分支。Sunshine、moonlight-qt 子模块已指向它们的 `onedesk` 分支（本机已拉完整历史）；tailscale 子模块还指官方（没补丁，CI 要拉它，换前得给 CI 配读私有仓库的令牌）。补丁另导出在 `upstream/patches/`。moonlight 补丁 `client-skip-pin`（51d32456）：开流带 `onedesk_grant`，编译通过。
- 主界面（K-01 最薄版本，2026-12-09）：`src/app/`（C++ 视图模型：`ipc/ipcclient` 本机接口客户端、`DevicesModel`、`SessionModel` 放行后建 moonlight 的 NvComputer 带放行码开流、`AgentModel`）+ `src/ui/`（QML：`Theme.qml` 由 `tools/gen_theme.py` 从 tokens.json 生成，`base/OdButton`、`OdStatus`，`devices/`，`pages/DevicesPage`，`host/ControlBanner`、`AgentRoot`）。经 moonlight 补丁 `ui-home` 挂进：`app.pro` 在 `ONEDESK_UI_PRI` 有值时 include `src/ui/onedesk.pri`（qmake 时用 protoc + qtprotobufgen/qtgrpcgen 生成本机接口代码）；`Moonlight.exe --agent` 是后台模式。本机试界面：`python tools/dev/fake_pair.py` 起假组网两台电脑，按它打印的地址设 `ONEDESK_IPC` 再启动（evidence.md）。
- K-03 允许被控与权限（2026-12-09，单机完成）：组网服务 `guard/` + `hostctl.ReportPermissions`（Mac 的屏幕录制、辅助功能按进程授权，由推流进程回报）；请求控制先查本机就绪（`WAITING_LOGIN` / `MISSING_PERMISSION`，在准入状态机之外）；`ipc.GetSettings / UpdateSettings`；系统服务注册（Win 服务 + HKLM Run，Mac LaunchDaemon + LaunchAgent）。主界面 `src/app/host/HostModel`、`wizard/WizardModel`，QML `pages/WizardPage`（首次向导，没登录时设备页自动推出）、`pages/HostSettingsPage`（本机设置）、`host/PermissionList`、`base/OdSwitch`。自动验收 8 条绿（T-R002-1、T-R003-1～3、T-R004-2、T-R005-1、T-R011-2、T-R016-1），46 待做、0 失败；单机实测截图在 evidence.md。`fake_pair.py --fresh --mac-perms none` 走首次向导和缺权限，运行中输入 `grant 屏幕录制` 模拟授权。T-R011-1 移到 K-05、T-R011-3 移到 K-02。还差：推流进程（Mac）调 `ReportPermissions`、真机验 E9 和开机自启。
- K-04 会话功能（2026-12-09，单机完成）：画质默认值 = moonlight `StreamingPreferences`（1080p60、20 兆比特每秒）；moonlight 补丁 `own-settings` 把设置放进 `%APPDATA%\onedesk\onedesk.ini`（不和官方 Moonlight 共用注册表，待用户确认替代 `ui.json`）。主界面 `src/app/session/`：`SessionModel` 加显示器、画质（只改内存、`interrupt()` 后同一台电脑清掉放行码重开流）、`switchDisplay`、`defaultQuality`；`ClipboardSync`（控制端在 SessionModel、被控端在 AgentModel，记“两边最近对上的文字”防回声）。QML `session/StreamToolbar`（置顶小窗）、`QualityPanel`、`SessionLayer`、`QualityDefaults`（本机设置）、`FakeStreamWindow`、`base/OdSlider`。显示器由推流进程回报：`hostctl.ReportDisplays`（`src/host/` 订阅时和每 10 秒、无会话时列；编号从 1 起、0 = 主显示器，`capture_position` 换算），Sunshine 补丁 `host-switch-display`（走自带 `mail::switch_display`）。开发：`fake_pair.py` 的 MacBook Pro 报两块显示器，主界面加 `ONEDESK_FAKE_STREAM=1` 用替身窗口代替串流。T-R007-1～3 绿、补充 3 条，全套 61 条通过 42、待做 19、失败 0；改坏 4 处都变红。还差真机：moonlight 重开流调画质、Sunshine 真切显示器、真剪贴板、T-R007-4～7。
- K-08b 内置 VNC 查看器（2026-12-09，单机完成）：Win 控制 Mac 的兜底。子模块 `upstream/libvncserver`（0.9.15，无补丁）由 `tools/build/libvncclient.cmd` 编成静态库（OpenSSL 用 moonlight 的、zlib 用 Qt6Core 导出的），`onedesk.pri` 只在 win32 链接、定义 `ONEDESK_VNC`。`src/app/vnc/`：`VncSession`（单独线程跑收发循环，只接受 ARD 认证，账号密码交出即抹）、`VncView`（等比画面、键鼠）、`vnckeys`（用户选的 Ctrl→Command）；`src/ui/vnc/VncWindow.qml`、`base/OdTextField.qml`。`DevicesModel.vncRequested` → `DevicesPage` 建窗。开发：`fake_pair.py --fallback` 带假屏幕共享 `tools/dev/fake_vnc.py`（5901，账号 dev / dev-pass），主界面设 `ONEDESK_VNC_ADDR`；冒烟 `tools/dev/vnc_smoke.py`（用 `tools/dev/uia.ps1` 按界面）14 步全过，改坏 4 处都抓到。还差真机：真 Mac 的 ARD、Command 键是不是 Super_L、Retina 帧率。
- K-08 兜底远程桌面（2026-12-09，单机完成）：防火墙规则一处算出 `guard.FirewallFor(版本, 设置, 本人其他电脑地址)`（`src/svc/guard/firewall.go`）：47910 永远只放组网网段、推流端口允许被控时只放组网网段、兜底端口（Win 3389 / Mac 5900）只放本人其他电脑的组网地址；启动、设置变化、每次组网发现后重算，每 60 秒校验。Win netsh + 改注册表开系统远程桌面 + 禁用系统“远程桌面”规则组，`EditionID` 以 Core 开头是家庭版（不支持）；Mac pf 子锚点 `com.apple/onedesk`。`peer.FallbackPlan` 只认同一用户编号，返回矩阵结果（`node/fallback.go`）；`Status.os_edition`、`Settings.fallback_supported`。主界面：本机设置「兜底远程桌面」开关（先提示要系统账号密码，`host/SettingRow.qml`），检查器“用兜底远程桌面连接”（Win `mstsc /v:`、Mac `vnc://`、要装 Windows App 时开下载页），`DevicesModel` 的单件动作合成 `acting` / `actionFinished`。假组网：系统版本 `edition`、组网服务把防火墙规则 POST 给 `/firewall`，驱动按规则判可达。自动验收 36 条绿（新增 T-R010-1～5、T-R005-2、T-R006-9），22 待做、0 失败；补充测试 `test_fallback_firewall.py`；改坏 7 处都变红。`fake_pair.py --fallback` 看各种情况。还差：真机（Win 开远程桌面和规则组、Mac pf、T-R010-6、T-R005-4）。
- K-07 守护与远程重启（2026-12-09，单机完成）：组网服务启动时拉起推流进程并守护（1 秒后重拉，5 分钟内 3 次 30 秒内退出标“推流服务异常”停下，拉不起来也算失败；Mac 没人登录时暂停）；`peer.RemoteRestart` 只认同一用户编号、同一请求编号只执行一次，`ipc.RemoteRestart` 转发；`Status.host_state` 报 STARTING / ABNORMAL，标签 `host_abnormal`、请求控制回 `HOST_ABNORMAL`。Win 以 SYSTEM 令牌改会话号拉进控制台会话；Mac `launchctl kickstart` 拉 `com.onedesk.host`（`install -host` 登记，KeepAlive 关）。开发机找不到推流程序时不守护。主界面检查器“远程重启服务”（异常时是主按钮）和异常说明。自动验收 28 条绿（新增 T-R009-1～6），29 待做、0 失败；改坏 5 处都变红。`fake_pair.py --crash` 看异常和远程重启。还差真机：Win 换用户登录后推流进程跟着换会话、Mac launchctl。
- K-02 设备列表全貌（2026-12-09，单机完成）：`node/peer.go` 的发现改成一遍并行握手、全部结束才推列表（`Node.Discover`，测试构建在每次应用假组网状态后、回执前调一次，列表读取不再靠“安静窗口”）；同一安装编号的节点合成一行（在线优先，都离线取晚的；本机旧节点并进本机行）；离线行来自 `peercache`；分组：同用户 = 我的电脑，`Node.Shared` = 分享给我的（tsnode 里是“用户不是本人且不是 ShareeNode”，E8 待真账号确认）；版本表 `Options.VersionTable`（新的一方查表，`HelloReply.min_app_version`），不兼容不订阅状态、`ipc.Connect` 回 `VERSION_TOO_OLD`；`ipc.Recheck` 对每个在线节点 disco ping（10 秒），2 分钟内以结果为准。主界面 `DevicesModel` 加分段过滤、搜索、分组、`device(id)` 检查器数据、`recheck`；QML `base/OdSegmented`、`base/OdSearchField`、`devices/DeviceInspector`、`ConnectionPath`、`DeviceGroupHeader`。文字都在 `errors.md`（新加「检查器说明」一节，驱动的 `_detail_lines` 和 C++ 同源）。自动验收 22 条绿（新增 T-R004-1、T-R004-3、T-R008-1～2、T-R017-1～2、T-R011-3），35 待做、0 失败；改坏 4 处都变红（`evidence/k02-mutation.txt`）。`fake_pair.py --fleet` 起一整套电脑看列表各种样子，截图 `evidence/k02-ui-*.png`。还差：E8、真组网直连 / 中继、检查器渲染图和延迟曲线（随 K-07）。
- K-05 提示条细则（2026-12-09，单机完成）：准入状态机加控制台例外（`ConsoleChanged`：锁屏 / 登录界面不等提示条放行；回到普通桌面重发提示条，`Banner.show_seq` 加一，解锁限 1 秒、刚登录限 3 秒等 `BannerShownReport{request_id, show_seq}`，没等到 `BANNER_FAILED`；补出计时 `TimerRestore` 和宽限计时分开）。`guard` 判控制台（Win WTS 每 250 毫秒；Mac `/dev/console` + `ioreg`）；Win 刚登录时组网服务用会话令牌把后台模式拉起来。本机调用方校验：`WatchHost`、`ReportBannerShown`、`AnswerRequest` 只认控制台会话里登记路径的主界面（签名校验留 K-12）。后台模式：每次 `show_banner` 画好后回报、单实例、提示条拒绝关窗、排除出屏幕采集（`src/app/host/captureguard*`）。模型加锁屏 / 注销两种故障和修复 F5，`run_all.py` 13 项全部符合预期（约 10 分钟、二十几 GB 内存）。自动验收 13 条绿（新增 T-R011-1、T-R012-2、T-C4-1～3），44 待做、0 失败；`machine.go` 故意改坏 T-C4 会变红。冒烟：`python -X utf8 tools/dev/banner_restore_smoke.py`（真后台模式补出 / 没补出）。还差真机：T-R012-1、T-R012-3（Mac 关不掉、不进画面）、T-R012-4（Win 锁屏 / UAC / 刚登录 3 秒，要装成系统服务）。
- K-13 主界面对齐原型（2026-12-09，单机完成）：moonlight 补丁 `main-window` 普通启动载入自己的 `src/ui/MainWindow.qml`（标题“一体远控”、系统标题栏、Win11 Mica：`onedeskui.cpp` 的 `prepareMainWindow` / `decorateMainWindow`，`ONEDESK_NO_MATERIAL` 关掉）；`Shell.qml` = 侧栏（`shell/`：导航滑块、本机设置缺权限红角标、本机卡片）+ 设备页 / 本机设置；`DeviceList` 两层 ListView（底层画分组卡片和滑动选中，上层画行）；检查器 `DeviceHero`（渲染图在 `devices/art.js`）、`ConnectionPath`、`LinkStats`（延迟曲线）、`DeviceNotes`、`InspectorActions`（“···”菜单）；图标 `base/icons.js` + `OdIcon`，下拉 `OdSelect`；串流工具条和画质弹层改深色玻璃。组网服务加电脑形态 `form_factor`（`guard/hardware*.go`）和每 5 秒延迟采样 `Link.latency_samples`（`node/latency.go`）。并排截图 `evidence/k13-*-vs-prototype.png`。还差：Mac 的窗口材质和统一标题栏、深色模式截图。
- K-09 断网重连（2026-12-09，单机完成）：控制端组网服务判“正在重连”（`node/reconnect.go` 的 `follower`：到对方的 RequestControl 流断了或串流窗口回报 `ipc.ReportStream{playing:false}`），每 2 秒 / 组网一变就用同一请求编号 `ControlRequest.resume` 重拨，被控端会话还在就回 `Resumed`、否则回 `Ended`（`endedLog` 记最近 16 次结束原因）；60 秒（`timing.ReconnectGrace`，假时钟）放弃发 `RECONNECT_TIMEOUT`。设备间 gRPC 心跳 10 秒 / 5 秒超时。主界面 `SessionModel` 认 moonlight 意外断流（出过画面后的 `displayLaunchError`）、不带放行码重开流；`session/ReconnectOverlay.qml` 盖住主窗口（原型 netDrop）；工具条橙色“正在重连”。顺带修了 K-04 的 `takeSession()` 清空指针（关窗口、调画质的处理从不触发）。`fake_pair.py` 加 `drop` / `restore` / `advance`。T-R018-1～3 绿、补充 5 条，全套 66 条通过 50、待做 16、失败 0，改坏 4 处都变红。还差真机：真 moonlight 断流重开、换 Wi-Fi、心跳在 WireGuard 上。
- K-11 iPhone PIN 配对（2026-12-09，单机完成）：Sunshine 补丁 0003 在配对请求进来时问 `hostctl.PinRequested`，组网服务 WhoIs 不是本机主人就拒绝（Sunshine `cancel_pairing`）；是本人就记一条等输 PIN 的配对（`ipc.Settings.pin_asks`，5 分钟过期），本机设置「iPhone 配对」（`host/PairingPinBox.qml`）输 PIN → `ipc.SubmitPairingPin` → `HostCommand.submit_pin` → Sunshine `nvhttp::pin` → `PairingFinished`，成功写 `trust.json` 的 `paired_phones`（`svc/pairing/phones.go`）。iPhone 开流没有放行码：`node/pairing.go` 的 `phoneAuthorize` 核对指纹 + WhoIs 用户编号，开流时替它走“本人自己的电脑发起请求”的准入路径（等提示条，2 秒），状态机只加 `HowPhone`。取消配对 `ipc.Unpair`。`fake_pair.py` 加 `iphone add / connect [bob]`。T-R019-1～2 绿、补充 `test_pairing_extra.py` 7 条，全套 73 条通过 59、待做 14、失败 0，改坏 4 处都变红，模型检查重跑通过，Sunshine 冒烟 6 步通过。还差：真 iPhone（T-R019-3）。
- K-10 掉线和过期提醒（2026-12-10，单机完成）：`node/notice.go` 每遍发现（`Discover`）用这一遍的组网状态判：我的电脑（同用户、非分享、在对端缓存里）这次运行里见过在线、之后离线满 10 分钟（`timing.OfflineNotice`，`Clock.At` 计时器）提醒一次；本机 `net.State.KeyExpiry`（tsnode 读 `Self.KeyExpiry`，假组网 `key_expiry`）剩 ≤ 14 天提醒一次、链接 Tailscale 后台；经 `HostEvent.notice` 推给后台模式，不重放。后台模式 `AgentModel.noticeArrived` → `host/NoticeStack.qml`（右上角独立顶层窗口、排除采集、12 秒消失、最多 3 张）→ `NoticeCard.qml`；`pin_requested` 也弹“「iPhone」在请求配对”。新令牌 `color.link`、`radius.notice`、`size.notice*`、`motion.noticeLife`、`color.logoTop/Bottom`。`fake_pair.py` 加 `expire 电脑名 天数`。T-R013-1～2 绿、补充 `test_reminders_extra.py` 7 条、Go `node/notice_test.go` 4 条，全套验收 80 条通过 68、待做 12、失败 0，改坏 9 处都变红。
- K-12 安装包、关于、自动更新（2026-12-10，Win 部分完成）：`tools/build/package_win.py` 打 WiX 4.0.4 MSI（`dist/onedesk-<版本>-win-x64.msi`，三个 exe 改名 onedesk.exe / onedesk-host.exe / onedesk-svc.exe，服务由 MSI 注册，允许降级回滚，含 wintun 0.14.1 共 64.3 MB；wintun 放 `build/wintun/`，不进仓库）；`tools/build/stamp.py` 把 `VERSION`、git 提交、`packaging/release-key.pub` 写进组网服务；`src/svc/update/` 验签过名的 `update.json`（ECDSA P-256，公钥写死）、防降级、同句柄校验后 msiexec；`node/update.go` 启动 1 分钟后、之后每天查，通知“一体远控 X 可以更新”只弹一次；`ipc.GetAbout` + `src/svc/about/third_party.json`；主界面 `AboutModel`、`UpdateCard`、`AboutSection`、侧栏角标。验收 86 条通过 76、待实现 10。剩：Mac 安装包、发布证书（用户本人）。T-R014-1 随 K-06 已通过。运维手册 `docs/system/runbook.md`。
- K-06 分享与允许（2026-12-10，单机完成）：`src/svc/trust/`（trust.json 读写，一把按路径的锁；`always.go` 总是允许名单，先写盘再改内存）、`src/svc/history/`（history.jsonl，只记连上的会话，500 条 / 180 天）；`node/share.go`：`danger()`（不是控制台回 CONSOLE_ONLY、有人控制回 IN_SESSION，接到所有危险操作）、跳板限制 `hijackedLocked()`（被非本人控制时本机列表只剩自己，Connect / RemoteRestart / FallbackPlan 回 IN_SESSION）、收回分享 `checkShares`（节点不见隔 5 秒再确认才 ShareRevoked）、`GetShares` / `SetAlwaysAllow`（打开要对方是被分享人 `net.Node.Sharee`，否则 NOT_SHARED）/ `SharePageUrl`；状态机新事件 `AlwaysSet`（正弹窗时打开等于允许，模型加 `toggle` 故障）；`net.Who.UserLogin` 进允许弹窗；设计第 0 步“再连同一台复用会话”（`sessionTo` / `rejoin`）。主界面：`AgentModel` 的允许请求队列 + `host/AllowPrompt.qml`；`src/app/share/ShareModel` + `pages/SharePage.qml`、`share/ShareRow`、`ShareEmpty`；侧栏“分享管理”；基础组件 `OdCheckbox`、`OdTable`、`OdGroupCard`、`OdSectionTitle`。`fake_pair.py --share` 起被分享人 bob、carol。真 Tailscale 分享待实验 E8。
- 接下来：先查换机安装后本机服务异常，再做 K-01 Windows 控制 Mac 实际出画面及 `evidence.md` 中的各项真机验收。K-06 的真分享需第二个 Tailscale 账号（实验 E8），K-11 需真 iPhone。用户已生成发布证书，签更新清单的步骤见 `docs/system/runbook.md`。
- Windows 0.1.0 换机反馈：用户日志确认内嵌组网未注册原生路由，服务在打开本机通道前退出。已在 `src/svc/net/tsnode` 补平台路由注册，Windows 回归由红转绿，macOS arm64 交叉编译通过。签名修复包 `dist/onedesk-0.1.1-win-x64.msi` 已生成并核对升级元数据，待原测试机覆盖安装验收，见 `specs/001-一体化远控/bugfix.md` 与 `evidence.md`。
- 需求 002：用户已确认 Meridian Desk、原创图标、选盘、自动建应用子目录、默认桌面快捷方式、可选开机自启，以及安装向导和应用内动效。需求核验已通过，样式页、风格样张和术语表已更新。`verify-msi.ps1` 在旧包上确认新品牌、桌面快捷方式、应用子目录三项预期失败。可点击原型和设计已写入 `specs/002-Windows安装与品牌体验/`，待核验。现有 0.1.1 修复包仍是旧品牌。
- 原型反馈：用户认为首版软件原型不如核验台旧版。002 复用 001 核验台原型的三栏、检查器、设备渲染和连接动效，应用新品牌、原创图标与侧栏细化。改版已通过 Devflow 核验。
- R-027 改名（2026-12-11）：`ipc.RenameDevice` / `peer.Rename`（只认同一用户编号）→ `node/rename.go` → `Tailnet.SetName`（tsnode 改 tailscaled `Hostname` 偏好）；界面 `src/ui/devices/DeviceName.qml`（铅笔、输入框、✓）。R-028 设置里一键更新：从私有发布仓库 `Rickiesmr/meridian-desk-releases` 用编进去的只读令牌取；安装包升级 / 卸载时结束旧的 `onedesk.exe`，新组网服务按数据目录 `last-version` 发现版本变了就以登录用户身份打开主界面（`src/svc/node/reopen.go`）；发布用 `tools/release/publish.py`（本人运行、输私钥密码）。
- 需求 002 实现：`packaging/win/` 原生 MSI 嵌入向导，`tools/build/package_win.py` 保留旧升级识别。安装选址、自启、公共桌面链接与品牌已打包。`dist/Meridian-Desk-0.1.7-win-x64.msi` 为已签名测试版（0.1.7 含 R-028～R-032，没编进发布仓库令牌、不会自动更新）（0.1.3 修向导黑底并按原型重画；0.1.4 非系统盘能装、首次向导重排加动效；0.1.5 组网网卡自己的编号、画质跟随被控屏幕、绝对鼠标和本机光标、自己的串流等待页、被控端提示条诊断日志；0.1.6 检查器里改电脑名并同步成 Tailscale 机器名 R-027），包结构、向导隔离预检、假组网主界面与 `python tools/test.py` 已验，验收 99 条：96 通过、3 待实现（Mac 安装包、提示条两条）、0 失败。完整 MSI 尚待换机安装、重启、自启两种设置、升级与卸载，见 `specs/002-Windows安装与品牌体验/evidence.md`。
- 2026-12-11 界面反馈一批（未打包，下一版 0.1.7）：串流工具条点别处收回、平时收起只露把手、加“窗口 / 全屏”“最小化”（moonlight 补丁 0008）；侧栏改版（彩色图标块、浮起选中卡）和底部一键收起（QtCore Settings 记在本机，默认张开）；图标换亮（`src/ui/meridian.svg`、`packaging/win/meridian.ico`）；「防止电脑休眠（强烈推荐开启）」改名。证据见 001 evidence.md 末节。
- 已定：继续用 Tailscale 服务、不自建 Headscale；分享用简化页面，不存 API 密钥。
- R-029（2026-12-11，0.1.7）：分享管理改成「本设备」卡 + 三步说明（`src/ui/share/ThisDeviceCard.qml`、`InviteSteps.qml`）；剪贴板识别邀请链接 `share/InviteWatcher.qml` + 规则 `share/invite.js`（验收用 Node 跑）+ C++ `src/app/share/clipboardwatch.*`；本机设置「远程协助剪贴板识别」默认开。
- R-030（2026-12-11，0.1.7）：组网服务每 3 秒按网卡名认代理软件虚拟网卡（`src/svc/guard/proxytun.go`），经 `Account.proxy_tun` 推给主界面，设备页顶上提醒 + 复制绕开设置（`src/ui/devices/ProxyTunNotice.qml`）。Mac 不检测；没在真装 Clash 的电脑上验。
- R-031（2026-12-11，0.1.7）：被控时发送浮窗（`src/ui/host/FileDropPad.qml` + `src/app/agent/filesender.*`）把文件按 1 MB 一块经 ipc `SendFileChunk` → peer `PushFileChunk` → 控制端 Connect 流 `file_chunk` → `src/app/session/filereceiver.*` 写进「下载」（.part 改名、重名加 (1)、Zone.Identifier）。规则在 `src/svc/node/sendfile.go`。开关 `host/dropSendPad` 在本机设置「远程协助」（`src/ui/host/AssistSettings.qml`）。
- R-035（2026-12-11，0.1.7）：串流工具条「文件传输」面板（`src/ui/session/FileShelfPanel.qml`、`ToolbarPanels.qml` + `src/app/session/fileshelf.*`）：只把清单经 ipc/peer `OfferFiles` 同步给被控端，被控端发送浮窗（`src/ui/host/SharedFileList.qml` + `src/app/agent/filefetcher.*`）点下载开 ipc `DownloadFile` 流 → peer `RequestFile` → 控制端 Connect 流 `file_wanted` → 主界面用 `SendFileChunk` 按块发 → 被控端 `PushFileChunk` 按传输编号认出是自己要的。被控端只收自己点了下载的；会话结束（收起提示条）清空。规则在 `src/svc/node/fileshelf.go`。面板每个文件写对方下载到哪一步（控制端按发块自己算）、下半截“从对方拿文件”列本次收到的（`ShelfReceived.qml`），被控端浮窗新文件闪三下；文件大小统一用 `sizeText()`（`src/app/ipc/ipcclient.h`，写“KB”不写“kB”）。
- R-035 反方向（2026-12-11，0.1.8）：被控端的发送浮窗不进推流画面（`captureguard.h`），控制者看不到、拖不上去；改成会话中被控端剪贴板里出现本机文件就由后台模式放上（`AgentModel` 里也用一个 `FileShelf`），ipc `OfferFiles`（被控端的 request_id）→ peer `OfferFiles`（`from_host`）→ 控制端 Connect 流 `peer_offers` → 面板“从对方拿文件”（`ShelfReceived.qml`、`ShelfPeerRow.qml`）；点下载 ipc `FetchFile` → peer `RequestFile`（`host_file`）→ 被控端 `HostEvent.file_wanted` → 后台模式 `SendFileChunk` 按块推，走 R-031 的路存进控制端「下载」。规则在 `src/svc/node/fileshelf_reverse.go`，测试 `tests/acceptance/test_file_shelf_reverse.py`。
- R-036 公网 IPv6 直连（2026-12-11，0.1.9，设计 `docs/adr/0002-公网直连.md`）：被控端分享管理页「公网直连」（`ui/share/DirectCard.qml`，ipc `SetDirect`）在本机公网固定 IPv6 的 47911 开 TLS 入口（`src/svc/node/direct.go`，只放请求控制等 9 个方法），显示连接码（`src/svc/direct/code.go`：地址+端口+证书指纹）和 6 位 PIN（`direct/pin.go`：错 5 次锁 10 分钟换 PIN）；控制端设备页「用连接码连接」（`ui/devices/DirectConnectDialog.qml` → `SessionModel.connectDirect` → ipc Connect 带 `direct_code`）先 TLS 握手核对指纹再请求；允许弹窗写明公网直连和证书前 8 位；总是允许按 `direct:` 加客户端证书指纹记。直连会话不支持被控端往控制端推（`DIRECT_ONE_WAY`，工具条不显示文件传输）。假组网用回环 `::1`（`ONEDESK_FAKE_IPV6`）。测试 `tests/acceptance/test_direct.py`、`src/svc/node/direct_test.go`。没做：真机两台验（T-R036-3，先跑 `tools/dev/ipv6_probe.ps1`）、Mac 取公网地址。
- R-032（2026-12-11，0.1.7）：向导第 1 步等浏览器授权时的等待卡片 `src/ui/wizard/LoginWaiting.qml`（三步、倒计时、再打开 / 复制链接 / 取消），WizardModel 加 `loginUrl`、`loginDeadline`、`cancelLogin`、`copyLink`。登录仍在系统浏览器。
- deferred（见 `.devflow/state.json`）：实验 E3、E7、E8、E9；验收驱动层接真实组件；K-12 剩下的（Mac 安装包、干净 Win 电脑真装、后台模式代码签名校验）。

## 6. 关键决策与约定
- 开发流程用 devflow，类型新系统、规模大；profile 记为 `web`，但实际是桌面客户端：“数据库”换成本机配置文件，“接口”换成模块接口和设备间控制协议。
- D-02 源码级合并（用户选定，推荐过外壳整合）：一个安装包一套界面，运行时至少分系统服务（组网+守护）、推流工作进程、用户界面三部分。
- D-05 每人用自己的 Tailscale 官方账号，跨人用设备分享；D-08 同账号自动配对、跨人首次需被控端点允许。
- 整体许可证 GPL-3.0（Sunshine、Moonlight 均 GPL-3.0；Tailscale、Headscale 为 BSD-3）。Sunshine 仓库已迁到 SunshineStream/Sunshine。
- D-S2-6：跨人分享不在软件里存 Tailscale API 密钥，改为打开 Tailscale 后台分享页。
- 视觉：用户要求“高级感、苹果风、动效丰富”（否掉了第一版 wx-theme 暗色）。推荐风格 A macOS Sequoia 原生（候选 B visionOS 玻璃、C Pro 石墨），深浅跟随系统；招牌元素是检查器里的电脑渲染图 + 实时连接路径；苹果系统色做文字时已调深到 WCAG AA。代码只用 tokens.json 生成的令牌，间距 4 的倍数。
- 文档、交流用中文。
- 有界面的切片收尾时必须和原型同尺寸并排截图（`python tools/dev/proto_compare.py`，`docs/standards/ui-design.md`「和原型对照」），写清对上的和有意不同的；单测、验收全绿不算界面做完（2026-12-09 复盘：主界面和原型差很多，因为窗口外壳没有任务负责、推迟的事只写在注释里、验证只看状态文字）。代码里“X 随 K-xx 做”必须写进 K-xx 任务行（`tools/check/deferrals.py`）。

## 7. 已知问题与坑
- 后台模式靠临时目录里的锁只留一个；断了线的旧后台模式会占着位置。组网服务拉起的后台模式带 `--replace` 会结束旧的接管（onedeskui.cpp），登录自启的不带。任务管理器里的名字来自打包时 `tools/build/winres.py` 写的版本信息（主界面自己的 meridian.rc 只放图标，开发版没有版本信息）。
- 静默升级（msiexec /qn）不会结束在跑的程序，只把文件挪进 Config.Msi：旧后台模式不被服务认（提示条没能显示）、旧推流进程抢端口（没认出这台电脑）。0.1.7 起安装包结束 onedesk.exe 和 onedesk-host.exe，组网服务启动时也先结束残留推流进程；从 0.1.6 及以前升上来的那一次仍可能残留，重启电脑即可。
- 安装位置检查（`packaging/win/install_paths.cpp`）：第二块硬盘根目录默认给已验证用户“修改”，根目录本身只拦删下级、改权限、改所有者；安装文件夹必须靠 `package_win.py` 里的 PermissionEx 断开继承，删了它装到 D 盘会在安装时第二道检查失败。
- 内嵌 tailscale 的 `net/tstun` 在 init 里把 wintun 网卡编号写死成官方客户端的；装着官方客户端的电脑上建网卡失败、服务起不来。我们的编号在 `src/svc/net/tsnode/tun_windows.go`，发布后不能改。
- 串流用 moonlight 的绝对鼠标并显示本机光标（相对鼠标会把光标锁在串流窗口里，点不到工具条）；代理软件的虚拟网卡（TUN）会接走组网 UDP，局域网也绕远，让 `onedesk-svc.exe` 和 `100.64.0.0/10` 直连。
- 界面改动要在默认、最大化（如 1600×1000）和最窄（<980，左栏收起）三种窗口下截图看；只看默认尺寸会漏掉“窗口一大内容就散”（0.1.3 首次向导）。不编整个主界面的预览办法见 specs/002 evidence.md「0.1.4」。
- 自绘的 Win32 窗口用 `AnimateWindow(AW_BLEND)` 淡入时必须处理 `WM_PRINTCLIENT`（和 `WM_PAINT` 画同一份），否则淡入取到黑底、部分电脑淡入后一直黑（0.1.2 安装向导）。核对办法：直接发 `WM_PRINT` 截图，不要只看 PrintWindow（新系统上它取的是合成后的画面，看不出来）。
- 推送 `.github/workflows/` 要 gh 授权带 workflow 权限（`gh auth refresh -h github.com -s workflow`，浏览器授权后还要回终端按回车）。
- 测试和检查脚本里读写文件一律写 `encoding="utf-8"`：中文 Windows 默认 GBK、GitHub 的 Windows 机器默认 cp1252。
- 编 Sunshine 要从 PowerShell / cmd 启动 MSYS2（`MSYSTEM=UCRT64`、`MSYS2_PATH_TYPE=inherit`，跑 `tools/build/sunshine.sh`），不要从 Git Bash 里启动：那样 USERPROFILE、APPDATA、PROCESSOR_ARCHITECTURE 传不进去，FFmpeg 下载名缺架构、npm 找不到、dotnet 装 WiX 报 path1 为空。Sunshine 配置要 .NET SDK（已装 9.0.321）和原生 Node。
- Sunshine 完整历史极大（克隆 500 MB 还没完），子模块一律用 `--depth 1 --shallow-submodules` 浅克隆固定标签。
- Git Bash 的 heredoc 里写 Windows 路径会把 `\6` 之类转成控制字符，改文件里的路径用编辑工具，别用 sed/heredoc。
- 新装的 Go 不在已打开终端的 PATH 里，`tools/test.py` 会退回 `C:\Program Files\Go\bin\go.exe`。
- 运行 devflow 的 Python 脚本时加环境变量 `PYTHONIOENCODING=utf-8`，否则 Windows 控制台中文乱码。
- 验收驱动层每个动作必须写 `return pending(...)`（少了 return 干跑时会返回 None）；干跑靠给所有 `assertXxx` 包一层吞掉断言失败，只 patch `fail()` 不够（assertTrue 直接 raise）。
- Moonlight.exe 要 AntiHooking.dll 放在旁边，否则启动报 0xC0000135（缺 DLL，系统弹框挂住进程）；`tools/build/moonlight.cmd` 已自动复制。Moonlight 是 GUI 程序，`--version` 也会弹框挂住。日志：标准错误被重定向时写到重定向文件，否则写临时目录 `Moonlight-*.log`；便携模式看当前目录有没有 `portable.dat`。
- 模型检查不要一次跑太大：每人请求 2 次、故障 1 次、消息通道积 2 条时最大一项（注销）约 1350 万状态，13 项同时跑要二十几 GB 内存；放宽任何一项都可能撑爆内存（试过一次每进程 7 GB）。检查器只存状态的 64 位哈希。
- 同一台电脑连自己的地址时源地址由系统挑（可能是别的网卡），实验里按推流进程实际看到的地址发放行码；Sunshine 不配对就不保存 uniqueid，每次重启都变。
- 主界面（qmake）的坑：改了 qmake 参数或宏要 `qmake -r`（`moonlight.cmd` 已加），而且 nmake 不会因宏变了重编旧 .obj，要碰一下源文件；QML 令牌名不能是 on+大写（会当成信号处理器，读出来为空，`gen_theme.py` 已自动改名）；顶层 `Window` 不能嵌在没有窗口的 Item 里（会一直等父窗口，永远不显示）；ListView 委托里别在组件上重复声明同名 required 属性（会遮住组件自己的属性）。
- 不要在开发机上跑 `onedesk-svc install / uninstall`：会注册真的系统服务（权限分类器也会拦），开机自启留到真机和安装包验。
- 主界面 exe 旁边要有 `Qt6Grpc.dll`、`Qt6Protobuf.dll`（本机接口客户端用；`moonlight.cmd` 编完会复制，缺了双击会弹“找不到 Qt6Grpc.dll”）；编主界面要 protoc 在 PATH 里。
- Python 的 `write_text` 在 Windows 上写出 CRLF，改仓库文件用 `write_bytes` 或 `newline="\n"`；改含 Windows 路径的文件也别用 heredoc 里的 Python（反斜杠会被吃掉）。
- 后台模式的提示条和通知是透明顶层窗口，PrintWindow 截出来全黑：截卡片用 `qml.exe` 在不透明底上单独画组件、`grabToImage` 存图（K-10 证据的做法），实际是否弹出用 `tools/dev/uia.ps1 names -ProcId 后台模式进程` 读窗口文字。
- 截界面只用 PrintWindow 抓自己的窗口（scratchpad 的 grab.ps1 同款），**不要用屏幕截图**（CopyFromScreen）：会把用户桌面上置顶的私人窗口一起截进来（2026-12-09 截到过，已删）。PrintWindow 截不到 Mica，Mica 用 `DwmGetWindowAttribute(38)` = 2 验。PowerShell 变量不分大小写：脚本里 `$h`（窗口句柄）会盖掉参数 `$H`（高度）。
- 屏幕锁着时截不到屏：用 PrintWindow 抓窗口、UI Automation 按按钮（OdButton 已接 `Accessible.onPressAction`；设备行、分段也能按，搜索框用 ValuePattern 填字）。PowerShell 5.1 脚本里有中文要存成带 BOM 的 UTF-8，否则按 ANSI 读、解析报错。
- Windows 上组网服务刚把 `ipc.addr` 改名到位时，文件可能被杀毒软件短暂锁住，读到 PermissionError：驱动和 `fake_pair.py` 用 `live.read_addr` 重试。
- Win 上组网服务在会话 0，看不到控制台会话的 UAC 安全桌面（输入桌面按会话分开）；判控制台只能分“没用户 / 锁屏 / 普通桌面”，UAC 时提示条被盖住但窗口还在，T-R012-4 真机验。读不出控制台状态一律按普通桌面（要等提示条）。
- 测试版组网服务（假组网）设 `InsecureLocal`，不校验本机调用方；发布版取不到对端身份一律拒绝，所以开发时用发布版组网服务连主界面要主界面装在登记路径。
- 关掉兜底远程桌面只撤我们自己的防火墙口子，不把系统远程桌面（`fDenyTSConnections`）关回去，系统“远程桌面”规则组也保持禁用：用户可能本来就在用系统远程桌面，我们分不清是谁打开的。要关系统远程桌面得用户自己在系统设置里关。
- 兜底端口放行的“本人其他电脑”按组网用户编号判，离线的也算（地址不变）；从组网里删掉的电脑要等下一次组网发现后才撤出规则。
- 用管道读 `fake_pair.py` 的输出时（`vnc_smoke.py`），它起的子进程要显式给 stdout、stdin 给 `DEVNULL`：Windows 上子进程拿不到没指定的管道，共用父进程正在同步读的 stdin 管道会在启动时卡住。
- Qt 在 Windows 上不把密码框（`echoMode: Password`）的名字、说明交给 UI Automation，`OdTextField` 的外框做成带名字的组；Qt 的 `Text` 默认不进无障碍树，要读屏念的（失败原因）设 `Accessible.role`。
- 主界面的设置（画质默认值、客户端证书）在 `%APPDATA%\onedesk\onedesk.ini`，不在注册表；改默认画质测试前看一眼它。两端在同一台电脑上测剪贴板时共用一个系统剪贴板，两个方向之间要隔 2 秒以上，否则后写的会被先到的回写盖掉（不是产品问题）。控制端开流时会先推一次当前剪贴板（连接前复制的也能粘贴）；被控端写剪贴板读回核对、被占就重试 3 秒。`FakeStreamWindow` 真串流时也建着，只在它显示时才响应工具条的最小化 / 全屏（否则会把自己显示出来盖住屏幕）。后台模式断线重订阅：换连接（`resetIpcChannel`）不能在旧流的 finished 回调里做，会崩溃，放到重试定时器里、先放掉旧流。托盘图标测试会在 HKCU `Control Panel\NotifyIconSettings` 留下开发版条目，测完删掉。
- 核验台服务：`python <devflow插件>/tools/docs-build/serve.py --project .`，打开 http://127.0.0.1:8765/ 。
`/devflow:doctor` 自检（2026-12-07）：必须项全部就绪。缺项与退路：
- [建议] Trail of Bits 缺 `fp-check`：安装 `/plugin marketplace add trailofbits/skills` 后在 `/plugin` 里装 fp-check。退路：第 7 步安全发现的误报筛查改为人工逐条复核。
- [可选] 没装 TLA+（Java 25 已有）：第 4 步改用 Python 穷举检查器（见第 5 节），效果等同 TLC 的显式状态检查。
- 第三方插件不自动更新：在 `/plugin` → Marketplaces 打开自动更新，或手动运行 `claude plugin marketplace update rickie-devflow` 等命令后重启。

## 8. 变更日志（最近 10 条，新的在上）
- 2026-12-11：R-036 公网 IPv6 直连（连接码 + PIN，不经 Tailscale）做完，假组网真程序走通；主界面错误文字表补漏并加检查 `tools/check/error_texts.py`；版本 0.1.9。
- 2026-12-11：R-035 反方向：被控端上复制的文件列进控制端面板“从对方拿文件”，点下载存进控制端「下载」（ipc.FetchFile，peer from_host / host_file）；版本升到 0.1.8，以后每次打包给人装都加版本号（runbook）。
- 2026-12-11：R-035 面板补充：写明对方在哪下载、每个文件显示对方下载状态、加“从对方拿文件”一节、被控端浮窗新文件闪三下、大小写“KB”；修 spec 两张表的列数。开始公网 IPv6 直连（探测工具已写）。
- 2026-12-11：R-035 串流工具条「文件传输」：控制端拖进来 / Ctrl+V 放上文件，被控端发送浮窗里点下载（ipc.OfferFiles、DownloadFile，peer.OfferFiles、RequestFile，`node/fileshelf.go`、`src/app/session/fileshelf.*`、`src/app/agent/filefetcher.*`），会话结束两边清空；复制文件时剪贴板不再同步路径文字。分享管理改 PIN 关联待用户定方案。
- 2026-12-11：R-033 通知区域图标（`src/app/agent/trayicon.*`）、R-034 安装向导“安装明细”；修后台模式断线后崩溃（换连接改到回调之后）。
- 2026-12-11：修真串流时工具条“最小化 / 全屏”弹出开发用替身窗口、像卡死；修连接前复制的文字粘贴不过去、被控端剪贴板被占时丢字；剪贴板各段记日志（只记字数）；重打 0.1.7。
- 2026-12-11：修重装后仍“提示条没能显示”：组网服务拉起的后台模式接管断线的旧后台模式、断线换新连接；三个程序写上 Meridian Desk 的版本信息；重打 0.1.7。
- 2026-12-11：修升级后旧后台模式、旧推流进程残留导致别的电脑连不上；组网服务启动先结束残留推流进程，安装包也结束 onedesk-host.exe；重打 0.1.7。
- 2026-12-11：打包 0.1.7（签名，QtCore 模块在包里，升级时结束旧程序）；没有发布仓库令牌，这个包不自动更新；修打包脚本取源码地址。
- 2026-12-11：R-032 登录等待页（向导里等浏览器授权的卡片：三步说明、倒计时、复制登录链接、取消）。
