---
group: 系统
num: "05"
title: 数据字典（本机数据文件）
summary: 一体远控没有服务器数据库，本机数据是配置和状态文件。这里登记每个文件、每个字段的含义、取值和归属模块；tools/check/data_dict.py 会对照代码检查。
---

## 流程图

```mermaid
flowchart LR
    A["组网服务启动"]:::start --> B["读 settings.json"]:::step
    B --> C{"schema_version"}:::decide
    C -->|旧| D["按顺序迁移后使用"]:::step
    C -->|新于本程序| E["只读使用，提示升级"]:::branch
    C -->|相同| F["直接使用"]:::step
```

规则见 `docs/standards/database.md`。文件之间的关系、容量和敏感级别见 `specs/001-一体化远控/design.md`「数据」一节。

所有文件都只在本机，不上传；组网服务（SYSTEM / root）读写，界面只通过本机 IPC 读改（单向门 U-6、U-7）。

## 组网服务的数据（数据目录只给 SYSTEM / root 写）

### settings.json（组网服务设置）

- 位置：Windows `C:\ProgramData\meridiandesk\settings.json`；Mac `/Library/Application Support/meridiandesk/settings.json`。
- 归属模块：`src/svc/config/`（`store.go`）。
- 当前版本：1。

| 字段 | 类型 | 含义 | 取值 | 需求 |
|---|---|---|---|---|
| `schema_version` | 整数 | 文件格式版本，加字段时加 1 | ≥ 1 | R-014 |
| `allow_control` | 布尔 | 「允许被控」开关；默认关，首次向导里打开 | true / false | R-003 |
| `fallback_desktop` | 布尔 | 「兜底远程桌面」开关 | true / false | R-010 |
| `direct_on` | 布尔 | 「公网直连」开关（分享管理页）；默认关。开着时在本机公网 IPv6 的 47911 端口开入口，PIN 只在内存、不存盘 | true / false | R-036 |
| `no_sleep_on_power` | 布尔 | 「接电源时不睡眠」开关；默认开 | true / false | R-016 |
| `pause_airdrop` | 布尔 | 「远程时暂停隔空投送」开关，只有 Mac 起作用；默认开。0.1.50 加，旧文件里没有这一项时按默认值 | true / false | R-045 |
| `install_id` | 字符串 | 安装编号，首次启动生成，重装前不变；同一台电脑的多个组网节点据此合成一行 | UUID v4 | R-004 |

`no_sleep_on_power` 和 `install_id` 在第 3 步设计时加入。版本 1 还没发布，所以直接并进版本 1，不加迁移。

### trust.json（信任名单）

- 位置：和 settings.json 同目录，只有 SYSTEM / root 能写（敏感：决定谁能免询问控制本机）。
- 归属模块：读写在 `src/svc/trust/`（按路径一把锁、写临时文件再改名，两个键互不覆盖，K-06）；总是允许名单由 `trust/always.go` 管（准入状态机发 `SetAlwaysAllow` 动作，node 交给它写，先写盘再改内存），iPhone 配对由 `src/svc/pairing/` 管。文件坏了组网服务拒绝启动，不当成空名单（免得悄悄丢掉授权）。
- 同账号电脑和被分享人的推流证书**不在这里长期记**：每次请求控制时由控制端报指纹、绑定到这次会话，会话结束就作废（design.md「请求控制和放行」）。
- 当前版本：1。

| 字段 | 类型 | 含义 | 取值 | 需求 |
|---|---|---|---|---|
| `schema_version` | 整数 | 文件格式版本 | ≥ 1 | R-014 |
| `always_allow` | 数组 | 「总是允许」的人（被分享的人请求时不弹询问；收回分享时清除） | 见下 | R-006 第 3、5 条 |
| `always_allow[].person_id` | 字符串 | 那个人的 Tailscale 用户编号（单向门 U-3）；经公网直连来的人是“direct:”加他客户端证书 SHA-256 的前 8 字节十六进制 | 数字字符串，或 `direct:` 加 16 位十六进制 | R-006、R-036 |
| `always_allow[].display_name` | 字符串 | 加入时的显示名，只用于界面 | 任意 | R-006 |
| `always_allow[].since` | 时间 | 加入时间 | RFC 3339 | R-006 |
| `paired_phones` | 数组 | 用 PIN 配对过的 iPhone（官方 Moonlight） | 见下 | R-019 |
| `paired_phones[].id` | 字符串 | 配对编号 | UUID v4 | R-019 |
| `paired_phones[].name` | 字符串 | Moonlight 上报的设备名，只用于显示 | 任意 | R-019 |
| `paired_phones[].sha256` | 字符串 | 手机客户端证书指纹（手机证书只记在这里） | 64 位小写十六进制 | R-019 |
| `paired_phones[].person_id` | 字符串 | 配对时对手机组网地址 WhoIs 得到的用户编号；连接时指纹和用户编号都要对上 | 数字字符串 | R-019、design.md 安全设计 |
| `paired_phones[].paired_at` | 时间 | 配对时间 | RFC 3339 | R-019 |

### 推流服务端身份（stream-identity）

- 位置：Win 是和 settings.json 同目录的 `stream-identity.bin`，内容用 DPAPI 机器范围加密；Mac 是 System 钥匙串里服务名 `meridiandesk-stream-identity`、账户 `meridiandesk` 的通用密码（存十六进制）。测试构建存明文 `stream-identity.json`。
- 归属模块：`src/svc/pairing/`。首次启动生成，推流进程启动时经 `hostctl.GetServerIdentity` 取走，只在内存里用（单向门 U-11）。
- 敏感度：高（私钥）。不进日志。内容坏了或被删就重新生成；控制端每次开流都从 `Allowed` 拿最新证书，不受影响。
- 当前版本：1（字段增减时按 JSON 字段名兼容，不单独写 schema_version）。

| 字段 | 类型 | 含义 | 取值 | 需求 |
|---|---|---|---|---|
| `cert_pem` | 字符串 | 推流服务端证书，RSA 2048 自签名、20 年（照 Sunshine 自己生成的格式，moonlight 只认这种） | PEM | R-005、D-08 |
| `key_pem` | 字符串 | 证书私钥 | PEM（PKCS#8） | R-005 |
| `unique_id` | 字符串 | 推流服务的 uniqueid（serverinfo 里报给客户端），重启不变 | UUID v4 大写 | R-004、实验 E5 |

### history.jsonl（连接记录）

- 位置：和 settings.json 同目录；一行一条 JSON，只追加。
- 保留：最多 500 条、最长 180 天，超出时组网服务启动和每天一次裁剪。
- 归属模块：`src/svc/history/`。
- 内容不含剪贴板、画面、按键，只记谁、何时、多久；分享管理页“最近谁连过”读它（R-006）。只记建立了的会话，被拒、无人响应不记。

| 字段 | 类型 | 含义 | 取值 | 需求 |
|---|---|---|---|---|
| `v` | 整数 | 这一行的格式版本 | ≥ 1 | R-014 |
| `at` | 时间 | 会话开始时间 | RFC 3339 | R-006 |
| `person_id` | 字符串 | 控制者的 Tailscale 用户编号；公网直连的同上为 `direct:…` | 数字字符串，或 `direct:` 加 16 位十六进制 | R-006、R-036 |
| `who` | 字符串 | 控制者显示名（记录时的名字） | 任意 | R-006 |
| `from_device` | 字符串 | 控制端设备名 | 任意 | R-006 |
| `seconds` | 整数 | 会话时长（秒） | ≥ 0 | R-006 |
| `how` | 字符串 | 怎么放行的：本人账号 / 总是允许 / 电脑前的人点了允许 / 已配对 iPhone | own / always / asked / phone | R-006 |

### peers.json（对端缓存）

- 位置：和 settings.json 同目录。
- 归属模块：`src/svc/peercache/`（K-02；由 `node/peer.go` 的发现流程读写）。
- 用途：组网服务重启后，离线的电脑仍按上次握手结果显示在列表里（“离线”，第二行“N 天前在线”；多节点合成一行；FileVault 说明）。只补充组网状态里还存在的节点：节点从组网状态消失（比如收回分享），列表里就不显示。
- 当前版本：1。

| 字段 | 类型 | 含义 | 取值 | 需求 |
|---|---|---|---|---|
| `schema_version` | 整数 | 文件格式版本 | ≥ 1 | R-014 |
| `peers` | 数组 | 握手成功过的节点 | 见下 | R-004 |
| `peers[].node_id` | 字符串 | Tailscale 节点编号 | 字符串 | R-004 |
| `peers[].install_id` | 字符串 | 对方的安装编号 | UUID v4 | R-004 |
| `peers[].name` | 字符串 | 电脑名 | 任意 | R-004 |
| `peers[].os` | 字符串 | 系统 | win / mac | R-004 |
| `peers[].os_display` | 字符串 | 系统版本文字 | 任意 | R-004 |
| `peers[].form_factor` | 字符串 | 电脑形态，列表图标和检查器渲染图用；旧版本写的缓存没有这个字段，按台式机画 | desktop / laptop / mini / imac，可省 | R-004 |
| `peers[].app_version` | 字符串 | 对方一体远控版本 | 如 0.1.0 | R-017 |
| `peers[].filevault` | 布尔 | 对方是否开了 FileVault | true / false | R-011 |
| `peers[].last_seen` | 时间 | 上次在线 | RFC 3339 | R-004、R-013 |

### 标记文件（一行文字，用完就删或覆盖）

| 文件 | 内容 | 谁写 | 谁读 | 来源 |
|---|---|---|---|---|
| `last-version` | 上次运行的版本号 | 组网服务每次启动 | 组网服务启动时比对，版本变了就重开主界面 | R-028（`node/reopen.go`） |
| `reopen-ui` | `1` | 托盘菜单「重启」前主窗口开着 | 下次启动打开主界面后删掉 | 2026-12-11 托盘菜单重启 |
| `restart-agent` | `1` | 托盘菜单「重启」或主人远程重启软件 | 下次启动不管有没有后台模式都换一个新的，然后删掉 | 2026-12-11 |

## 主界面的数据（每个系统用户一份）

### ui.json（主界面偏好）

> K-04 实现时没有用这个文件（待用户确认，见 design.md「K-04 设计补充」第 2 条）：画质默认值和推流客户端证书存在 moonlight 自己的设置文件 `meridiandesk.ini`（moonlight 补丁 `own-settings`；键 `width`、`height`、`fps`、`bitrate` 等由 moonlight 定义），不和官方 Moonlight 共用注册表。下表保留原设计，确认后删或改。

- 位置：Windows `%APPDATA%/meridiandesk/ui.json`；Mac `~/Library/Application Support/meridiandesk/ui.json`（每个系统用户一份，界面自己读写，不经组网服务）。
- 归属模块：`src/ui/`（moonlight-qt 分叉里的偏好读写）。
- 当前版本：1。

| 字段 | 类型 | 含义 | 取值 | 需求 |
|---|---|---|---|---|
| `schema_version` | 整数 | 文件格式版本 | ≥ 1 | R-014 |
| `default_width` | 整数 | 串流默认分辨率宽，默认 1920（R-007 默认 1080p60）；0 表示跟随被控端 | 0 或像素 | R-007 |
| `default_height` | 整数 | 串流默认分辨率高，默认 1080；0 表示跟随被控端 | 0 或像素 | R-007 |
| `default_fps` | 整数 | 默认帧率，默认 60 | 30 / 60 / 120 | R-007 |
| `default_bitrate_kbps` | 整数 | 默认码率；0 表示自动 | 0 或千比特每秒 | R-007 |
| `window` | 对象 | 主窗口位置和大小，下次打开恢复 | x、y、w、h 整数 | — |

## 变更记录

| 版本 | 日期 | 改动 |
|---|---|---|
| 1（未发布，设计中） | 2026-12-08 | 第 3 步设计：settings.json 加 no_sleep_on_power、install_id；新增 trust.json、history.jsonl、peers.json、ui.json；设计评审后 trust.json 去掉 stream_certs、paired_phones 加 person_id |
| 1 | 2026-12-11 | settings.json 加 direct_on；trust.json、history.jsonl 的 person_id 可以是 `direct:…`（R-036 公网直连，旧版本读到不认识的编号只当普通字符串） |
| 1 | 2026-12-08 | 初版：allow_control、fallback_desktop |
