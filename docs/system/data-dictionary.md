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

规则见 `docs/standards/database.md`。

## settings.json（组网服务设置）

- 位置：Windows `C:\ProgramData\onedesk\settings.json`；Mac `/Library/Application Support/onedesk/settings.json`。
- 归属模块：`src/svc/config/`（`store.go`）。
- 当前版本：1。

| 字段 | 类型 | 含义 | 取值 | 需求 |
|---|---|---|---|---|
| `schema_version` | 整数 | 文件格式版本，加字段时加 1 | ≥ 1 | R-014 |
| `allow_control` | 布尔 | 「允许被控」开关；默认关，首次向导里打开 | true / false | R-003 |
| `fallback_desktop` | 布尔 | 「兜底远程桌面」开关 | true / false | R-010 |

## 变更记录

| 版本 | 日期 | 改动 |
|---|---|---|
| 1 | 2026-12-08 | 初版：allow_control、fallback_desktop |
