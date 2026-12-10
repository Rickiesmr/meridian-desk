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
4. 打包：`python tools/build/package_win.py`。它按发布构建编组网服务（版本号取仓库根目录 `VERSION`、提交哈希取 git、发布证书公钥取 `packaging/release-key.pub`，都由 `tools/build/stamp.py` 写进去），组装 `build\package\win\OneDesk\`，生成 WiX 源文件并打出 `dist\onedesk-<版本>-win-x64.msi`。只想看体积和安装流程、手头没有 wintun 时加 `--allow-missing-wintun`（这样的包装好后组网起不来，不能发布）。
5. 签名：设环境变量 `ONEDESK_SIGN_THUMBPRINT` 为发布证书在本机证书库里的指纹，打包脚本会用 Windows SDK 的 signtool 签三个 exe 和 MSI。没设时打出未签名的包并提示。

体积上限 Win、Mac 各 200 MB（R-001）；0.1.0 的 Win 包（含 wintun）是 64.3 MB。

## 发布证书和更新清单（开发者本人做，私钥不进仓库）

1. 生成一把 ECDSA P-256 私钥，放在自己电脑的密钥库或加密文件里；CI 要用时放 GitHub Actions 的加密机密。
2. 把公钥（PKIX DER 的 base64，一行）写进 `packaging/release-key.pub` 并提交——只有公钥进仓库。没有这个文件时编出来的是“开发构建”：能用，但不自动更新（`UPDATE_DISABLED`）。
3. 每次发布写 `update.json`：`{"version": "0.2.0", "notes": "一句话更新说明。", "files": {"win": {"url": "https://…/onedesk-0.2.0-win-x64.msi", "size": 字节数, "sha256": "小写十六进制"}, "mac": {…}}}`，用私钥对它的 SHA-256 做 ECDSA 签名（ASN.1 DER），存成 `update.json.sig`，和安装包一起传到发布页（`https://github.com/Rickiesmr/onedesk/releases/latest/download/`，仓库要公开）。
4. 签好以后不要再改 `update.json` 的任何一个字节（空格也不行），否则签名对不上，所有电脑都会拒绝这次更新（`UPDATE_SIGNATURE`）。

## 安装、升级、回滚

- **安装**：双击 MSI（要管理员）。装到 `C:\Program Files\OneDesk\`；注册系统服务 `onedesk`（自动启动，崩溃后 5 秒重启）；HKLM Run 写 `onedesk-agent`，任何用户登录后起后台模式；开始菜单“一体远控”。
- **升级**：主人在本机设置点“更新”（或直接装新版本的 MSI）。安装程序先卸旧版再装新版，`C:\ProgramData\onedesk\` 里的设置、配对、状态都保留。
- **回滚**：装上一版的 MSI 即可（MSI 允许降级）；配置文件由旧版本只读不写（docs/standards/database.md）。自动更新永远不会降级。
- **卸载**：设置 → 应用 → 一体远控 → 卸载。服务和登录自启都会删掉；`C:\ProgramData\onedesk\` 留着（重装后不用重新登录组网），要彻底清除手动删。

## 日志和数据在哪

| 内容 | Win | Mac |
|---|---|---|
| 组网服务数据（设置、配对、组网状态） | `C:\ProgramData\onedesk\` | `/Library/Application Support/onedesk/` |
| 组网服务日志（JSON，10 MB 轮转） | `C:\ProgramData\onedesk\logs\svc.log` | `/Library/Application Support/onedesk/logs/svc.log` |
| 更新下载目录、安装日志 | `C:\ProgramData\onedesk\update\`（`install.log` 是 msiexec 的详细日志） | `/Library/Application Support/onedesk/update/` |
| 主界面偏好 | `%APPDATA%\onedesk\onedesk.ini` | 随 Mac 安装包补 |

## 常见故障

| 现象 | 先看 | 处理 |
|---|---|---|
| “这个版本是自己编的，不能自动更新” | 程序编的时候没有 `packaging/release-key.pub` | 到发布页下载安装包装一遍 |
| “更新包的签名不对，为安全起见没有安装” | 发布页上的 `update.json` 是不是发布后又改过 | 重新签名上传；如果不是自己改的，当作发布页被篡改处理 |
| “下载的安装包和发布的不一致” | 下载被中断或被代理改过；`update.json` 写的大小、哈希对不对 | 再试一次；仍不行核对清单 |
| 装好后推流服务一直“异常” | `svc.log` 里推流进程的退出码；`onedesk-host.exe` 旁边有没有 `assets` 文件夹 | 重装；仍不行把日志发给开发者 |
| 装好后组网起不来 | 安装目录里有没有 `wintun.dll` | 用带 wintun 的正式安装包重装 |
