---
group: 系统层
num: 运维
title: 运维手册
summary: 打包、发布、安装、升级、回滚、日志位置和常见故障。docs/standards/deploy.md 要求的那份手册；K-12 起写，随各切片补。
---

## 流程图

```mermaid
flowchart LR
    A["编三个组件"]:::start --> B["python tools/build/package_win.py<br/>（Mac：CI 的 macOS 任务）"]:::step
    B --> C["签安装包、签更新清单<br/>（发布证书，开发者本人）"]:::step
    C --> D["发布页：安装包 + update.json + update.json.sig"]:::step
    D --> E(["装好的电脑每天查一次，<br/>主人点「更新」"]):::gate
```

发布靠一把开发者本人保管的发布证书（D-09）：它签安装包，也签更新清单；程序里写死它的公钥，所以证书一旦用于发布就不能换（换要先出一个带新旧两个公钥的过渡版本）。

## 打包（Win）

1. 编主界面：`tools\build\moonlight.cmd`（输出 `build\mlq\app\release\Moonlight.exe`，日志最后一行 `BUILD_OK`）。
2. 编推流程序：`tools/build/sunshine.sh`（MSYS2 UCRT64，从 PowerShell 启动；输出 `build\sunshine\sunshine.exe`）。
3. wintun：从 https://www.wintun.net 下载官方发布包（0.14.1，压缩包 SHA-256 `07c25618…ef51`，和官网公布的核对；`wintun.dll` 的数字签名应是 WireGuard LLC），把 `bin\amd64\wintun.dll` 和 `LICENSE.txt` 放进 `build\wintun\`（原样分发，不改名、不改内容）。
   - 虚拟显示器驱动（R-048）：从 https://github.com/VirtualDrivers/Virtual-Display-Driver/releases/tag/26.12.3 下载 `VirtualDisplayDriver-x64.Driver.Only.zip`（SHA-256 `9238068c…c066`），把 `MttVDD.inf`、`.cat`、`.dll` 和仓库里的 LICENSE（存成 `LICENSE.txt`）放进 `build\vdd\`，原样分发。打包脚本核对校验和；换版本时一起改 `package_win.py` 的 `VDD_FILES` 和 `packaging/win/virtual_display.cpp` 里的签名证书指纹。
4. 先改版本号：每次打包给人装（哪怕只多修了一处）都把仓库根目录 `VERSION` 的第三位加一，不重打同一个号（用户 2026-12-11：“为什么版本号一直是0.1.7，继续加版本号”；同号的包装上去分不清是哪一版，「关于」页和检查更新也看不出差别）。
5. 打包：`python tools/build/package_win.py`。它按发布构建编组网服务（版本号取仓库根目录 `VERSION`、提交哈希取 git、发布证书公钥取 `packaging/release-key.pub`，都由 `tools/build/stamp.py` 写进去），组装 `build\package\win\MeridianDesk\`，生成 WiX 源文件并打出 `dist\Meridian-Desk-<版本>-win-x64.msi`。只想看体积和安装流程、手头没有 wintun 时加 `--allow-missing-wintun`（这样的包装好后组网起不来，不能发布）。
6. 签名：设环境变量 `MERIDIANDESK_SIGN_THUMBPRINT` 为发布证书在本机证书库里的指纹，打包脚本会用 Windows SDK 的 signtool 签三个 exe 和 MSI。没设时打出未签名的包并提示。
7. **发布仓库令牌（R-028）**：装好的电脑从私有仓库 `Rickiesmr/meridian-desk-releases` 取更新，要编进一个只读令牌。在 GitHub 的 Settings → Developer settings → Fine-grained tokens 建一个：只选这一个仓库，权限只给 Contents: Read-only，有效期按你愿意多久换一次定（过期后已装的电脑查不到更新，要发一个带新令牌的版本让用户手动装）。存令牌用 `powershell -ExecutionPolicy Bypass -File tools/release/save_token.ps1`：它等你在 GitHub 点令牌的复制图标后按回车，从剪贴板读、只有 `github_pat_` 开头才存进用户环境变量 `ONEDESK_RELEASE_READ_TOKEN`，再清空剪贴板（2026-12-11 实测：直接在命令行粘贴或用 `Read-Host` 都容易存错，复制命令本身还会把剪贴板里的令牌换掉）。打包前 `$env:MERIDIANDESK_UPDATE_TOKEN = [Environment]::GetEnvironmentVariable('ONEDESK_RELEASE_READ_TOKEN','User')`；令牌不要写进任何文件或提交。没设时打包脚本提示“这个包装好后不会自动更新”，照样出包。令牌只能读这个仓库：被人从安装包里抠出来，也只能下载安装包，发不了假更新（清单要发布证书签名）。
   - Mac 包同样要设 `MERIDIANDESK_UPDATE_TOKEN`（`tools/build/package_mac.sh`，0.1.32 起）。编译机是远程 Mac 时，从 Windows 经 ssh 的标准输入传过去，不写进命令行、文件或日志；要在 Git Bash 里用 bash 管道，PowerShell 管道会在前面加 BOM（0.1.35/0.1.36 查更新 401）：`printf '%s\n' "$(powershell.exe -NoProfile -Command "[Environment]::GetEnvironmentVariable('ONEDESK_RELEASE_READ_TOKEN','User')" | tr -d '\r\n')" | ssh <Mac> 'IFS= read -r MERIDIANDESK_UPDATE_TOKEN; export MERIDIANDESK_UPDATE_TOKEN; cd ~/md-build/meridian-desk && source ~/md-build/venv/bin/activate && …package_mac.sh'`。签名不用另外准备：`package_mac.sh` 自己用编译机上的本地证书签（0.1.50 起），签完查推流程序的“指定要求”里有没有证书，没有就不出包（以前要先手动跑 `mac_local_signing.sh`，0.1.37、0.1.47～0.1.49 漏了，用户每次更新都要重新授权两项）。
   - Mac 包最低 macOS 14.4（0.1.43 起）：Qt 用官方预编译 6.12.1、miniupnpc 按 14.4 编成静态库，`package_mac.sh` 第一步调 `tools/build/mac_deps.sh` 准备到 `~/md-build/deps-14.4`（第一次要下 Qt，约 2 分钟），不再用 Homebrew 的 Qt。拼好后有程序或库要求高于 14.4 就失败、列出是哪个。从 Homebrew Qt 换过来的编译目录要先删 `build/mac/sunshine/CMakeCache.txt` 和 `build/mac/mlq`。
   - Mac 卸载：先点菜单栏 Meridian Desk 图标 →「退出 Meridian Desk」，再把「应用程序」里的 App 拖进废纸篓，组网服务几秒内撤掉自启登记并退出（svc.log 最后写“卸载完成”）。数据目录 `/Library/Application Support/Meridian Desk` 留着，要彻底清掉就删它。
   - Mac 包打完会在旁边出同名 `.dmg`（安装盘，`tools/build/make_dmg.sh`，要虚拟环境里装 `dmgbuild`、`pillow`）。`publish.py --pkg` 时同名 `.dmg` 自动一起传，不进更新清单。
   - 发布时 `publish.py` 加 `--pkg <Mac 包>`，清单里有 `mac` 一项，Mac 才查得到这个版本；只发 Win 包时 Mac 显示“已是最新”。

体积上限 Win、Mac 各 200 MB（R-001）；0.1.0 的 Win 包（含 wintun）是 64.3 MB。

## 发布证书和更新清单（开发者本人做，私钥不进仓库）

脚本 `tools/release/release_key.py`（要 Python 的 `cryptography` 包）。私钥只在你自己电脑上、用你设的密码加密，不经过仓库，也不经过 AI。

1. **生成（只做一次）**：`python tools/release/release_key.py new`。按提示设密码（至少 12 位）。它写出：
   - `%USERPROFILE%\onedesk-release\onedesk-release.pfx`：ECDSA P-256 私钥 + 10 年自签名代码签名证书（主题 `CN=OneDesk Release`），**立刻另存一份备份**（U 盘、密码管理器）；丢了以后已装的电脑都收不到自动更新，Mac 的授权也要重新给；
   - `packaging/release-key.pub`：公钥（PKIX DER 的 base64，一行），**提交进仓库**。没有这个文件时编出来的是“开发构建”：能用，但不自动更新（`UPDATE_DISABLED`）。已有这个文件时脚本拒绝重新生成。
2. **导入 Windows 证书库**（signtool 用）：`certutil -user -p "<密码>" -importPFX "%USERPROFILE%\onedesk-release\onedesk-release.pfx" NoRoot`；打包前设 `$env:MERIDIANDESK_SIGN_THUMBPRINT = "<new 打印的指纹>"`。自签名证书签出来，Windows 显示“发布者未知 / 根证书不受信任”，这是 D-09 接受的（首次打开的绕过办法写在发布说明里）。Mac 上把同一个 `.pfx` 导入钥匙串给 `codesign` 用，随 Mac 安装包做。CI 要用时 `.pfx` 和密码放 GitHub Actions 的加密机密。
3. **每次发布**：打好签名的安装包后运行 `python tools/release/publish.py --notes "一句话更新说明。"`（要 GitHub CLI `gh` 已登录、能写发布仓库）。它：
   - 检查发布仓库 `Rickiesmr/meridian-desk-releases` 是私有的、还没有这个版本的发布，安装包签过名；
   - 在 `dist\release-<版本>\` 写 `update.json`（`{"version", "notes", "files": {"win": {"url", "size", "sha256"}, "mac": …}}`，url 只用来认文件名），调 `release_key.py sign` 签名（这里输私钥密码）；
   - 建发布 `v<版本>` 标成 Latest，传安装包、`update.json`、`update.json.sig`，再按组网服务的读法读回“最新发布”，核对标签、文件和清单原文。
   加 `--dry-run` 只写清单和签名、不上传；Mac 的包用 `--pkg` 一起发。
4. 签好以后不要再改 `update.json` 的任何一个字节（空格也不行），否则签名对不上，所有电脑都会拒绝这次更新（`UPDATE_SIGNATURE`）。

## 安装、升级、回滚

- **安装**：双击 MSI（要管理员）。装到 `C:\Program Files\MeridianDesk\`；注册系统服务 `meridiandesk`（自动启动，崩溃后 5 秒重启）；HKLM Run 写 `meridiandesk-agent`，任何用户登录后起后台模式；开始菜单“一体远控”。
- **升级**：主人在本机设置点“更新”（或直接装新版本的 MSI）。安装程序先结束正在运行的主界面和后台模式，卸旧版再装新版，`C:\ProgramData\meridiandesk\` 里的设置、配对、状态都保留；新的组网服务起来后发现版本变了，屏幕前有人就重新打开主界面（R-028）。
- **回滚**：装上一版的 MSI 即可（MSI 允许降级）；配置文件由旧版本只读不写（docs/standards/database.md）。自动更新永远不会降级。
- **卸载**：设置 → 应用 → 一体远控 → 卸载。服务和登录自启都会删掉；`C:\ProgramData\meridiandesk\` 留着（重装后不用重新登录组网），要彻底清除手动删。

## 日志和数据在哪

| 内容 | Win | Mac |
|---|---|---|
| 组网服务数据（设置、配对、组网状态） | `C:\ProgramData\meridiandesk\` | `/Library/Application Support/meridiandesk/` |
| 组网服务日志（JSON，10 MB 轮转） | `C:\ProgramData\meridiandesk\logs\svc.log` | `/Library/Application Support/meridiandesk/logs/svc.log` |
| 更新下载目录、安装日志 | `C:\ProgramData\meridiandesk\update\`（`install.log` 是 msiexec 的详细日志） | `/Library/Application Support/meridiandesk/update/` |
| 主界面偏好 | `%APPDATA%\meridiandesk\meridiandesk.ini` | 随 Mac 安装包补 |

## 常见故障

| 现象 | 先看 | 处理 |
|---|---|---|
| “这个版本是自己编的，不能自动更新” | 程序编的时候没有 `packaging/release-key.pub` | 到发布页下载安装包装一遍 |
| “更新包的签名不对，为安全起见没有安装” | 发布页上的 `update.json` 是不是发布后又改过 | 重新签名上传；如果不是自己改的，当作发布页被篡改处理 |
| “下载的安装包和发布的不一致” | 下载被中断或被代理改过；`update.json` 写的大小、哈希对不对 | 再试一次；仍不行核对清单 |
| 装好后推流服务一直“异常” | `svc.log` 里推流进程的退出码；`meridiandesk-host.exe` 旁边有没有 `assets` 文件夹 | 重装；仍不行把日志发给开发者 |
| 装好后组网起不来 | 安装目录里有没有 `wintun.dll` | 用带 wintun 的正式安装包重装 |
| 关了显示器后连过去还是黑屏 | 那台的 `config\sunshine.log` 里有没有“虚拟显示器” | 写着“没起来”且问题码 28：驱动没装上，重装一次安装包；一行都没有：Windows 认为还接着显示器 |
