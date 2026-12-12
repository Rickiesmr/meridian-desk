---
group: 工程规范
num: "08"
title: 本机数据与配置规范
summary: 本项目没有服务器数据库。本机数据是配置和状态文件（设置、分享“总是允许”名单、配对证书、守护计数）。规定存放位置、格式、版本迁移和敏感数据保护，满足 R-014“更新后设置和配对不丢”。
---

## 流程图

```mermaid
flowchart LR
    A["要存一项本机数据"]:::start --> B{"敏感吗<br/>（私钥、证书）"}:::decide
    B -->|是| C["系统钥匙串 / DPAPI 加密"]:::step
    B -->|否| D["JSON 文件，带 schema_version"]:::step
    C --> E["数据字典登记一行"]:::step
    D --> E
    E --> F(["检查：字段都有说明，迁移函数齐全"]):::gate
```

## 存放位置

| 数据 | Windows | Mac |
|---|---|---|
| 服务的配置和状态（组网服务、守护、推流） | `C:\ProgramData\meridiandesk\` | `/Library/Application Support/meridiandesk/` |
| 用户界面设置（窗口位置、画质默认值） | `%APPDATA%\meridiandesk\` | `~/Library/Application Support/meridiandesk/` |
| 敏感数据（推流证书私钥） | Windows DPAPI（机器范围）加密后存文件 | 系统钥匙串（System keychain） |
| 组网登录状态 | tailscaled 自己的状态目录（`…\meridiandesk\tailscale\`） | 同左（`…/meridiandesk/tailscale/`） |
| 日志 | `C:\ProgramData\meridiandesk\logs\` | `/Library/Logs/meridiandesk/` |

## 规则

| 规则 | 执行方式 |
|---|---|
| 每个数据文件都在 `docs/system/data-dictionary.md` 登记：文件、每个字段的含义、取值范围、单位、归属模块 | 工具：`tools/check/data_dict.py` 对比 `src/svc/config/` 里的结构体字段 |
| 字段名用小写加下划线，用词来自术语表 | 工具：data_dict.py；用词靠评审 |
| 每个文件顶层有 `schema_version`；读到旧版本时按顺序跑迁移函数升级，迁移只加不删；读到更新的版本时只读不写并提示升级 | 工具：data_dict.py 检查每个版本都有迁移函数；组件测试 |
| 写文件用“写临时文件再改名”，断电不会写坏一半 | 评审 + 组件测试 |
| 私钥、证书不以明文落盘；组网密钥不出 tailscaled 的状态目录 | 评审 + gitleaks |
| 时间统一存 UTC 的 RFC 3339 字符串 | 评审 |
| 卸载时默认保留配置（重装后配对不丢），提供“彻底删除”选项 | 验收测试 |
| 服务的数据目录只允许系统账户和管理员写 | 安装脚本设置权限 + 评审 |
