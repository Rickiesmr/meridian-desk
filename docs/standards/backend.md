---
group: 工程规范
num: "06"
title: 服务开发规范（Go 组网服务 / C++ 推流进程）
summary: 组网服务 meridiandesk-svc（Go，含 tailscaled、守护、设备间协议）和推流进程 meridiandesk-host（Sunshine 分叉）的模块边界、错误、日志、权限和密钥规则。
---

## 流程图

```mermaid
flowchart LR
    A["主界面"]:::start -->|本机 IPC| B["组网服务 meridiandesk-svc"]:::step
    B --> C["tailscaled 内核<br/>upstream/tailscale"]:::step
    B --> D["守护 src/svc/daemon"]:::step
    B --> E["设备间协议 src/svc/peer"]:::step
    D -->|拉起 / 重启| F["推流进程 meridiandesk-host"]:::step
    E <-->|组网地址| G["其他电脑的组网服务"]:::branch
```

## 模块

| 模块 | 路径 | 职责 |
|---|---|---|
| 组网 | `src/svc/net/` | 启动和配置内嵌的 tailscaled，读状态（在线、直连 / 中继、过期时间） |
| 守护 | `src/svc/daemon/` | 拉起、监控、重启推流进程（R-009），Win 上把推流进程拉进用户会话 |
| 设备间协议 | `src/svc/peer/` | 允许请求、远程重启、版本握手、剪贴板中转（R-006、R-009、R-017、D-13） |
| 本机 IPC | `src/svc/ipc/` | 给主界面用的接口（契约在 `src/protocol/`） |
| 配置 | `src/svc/config/` | 本机配置和状态文件读写（见 database.md） |
| 推流扩展 | `src/host/` | 推流进程里我们加的部分：证书预置、只监听组网地址、显示器切换 |

## 规则

| 规则 | 执行方式 |
|---|---|
| 模块只通过对方包的公开接口调用，不跨包访问内部类型 | 工具：Go 的 `internal/` 目录 + depguard 规则 |
| 外部输入（IPC 请求、对端协议消息）在 `ipc/`、`peer/` 入口校验一次，内部信任类型 | 评审 + 协议解析的性质测试 |
| 设备间协议只在组网地址上监听，不监听 0.0.0.0；推流进程同样只绑定组网地址 | 工具：`tools/check/listen_addr.py` 扫描 Listen 调用；验收测试从局域网地址连应失败 |
| 本机 IPC 只允许本机连接：Win 用命名管道 + ACL，Mac 用 Unix 套接字 + 文件权限 | 评审 + 组件测试 |
| 远程重启、兜底远程桌面只接受同组网账号的请求（R-006 第 6 条），判断用 tailscaled 给出的对端身份，不信消息里自报的身份 | 评审 + 组件测试 |
| 统一错误类型：给界面的错误带错误码和中文提示，不带内部路径和堆栈 | 评审 |
| 结构化日志（Go `log/slog` JSON），写到日志目录并按 10 MB 轮转；不记录组网密钥、配对证书私钥、剪贴板内容 | 工具：`tools/check/log_secrets.py` 扫描日志调用里的敏感字段名 |
| 不在代码和配置里存任何 Tailscale API 密钥（D-S2-6）；组网登录状态由 tailscaled 自己保存 | 工具：gitleaks 提交前扫描 |
| Go：gofmt、go vet、golangci-lint 零告警 | 工具：提交前检查 |
| C++：clang-format、clang-tidy；推流进程里我们的代码集中在 `src/host/`，上游文件只留最小挂钩 | 工具 + 上游规范 |
| 时间常数（10 秒、30 秒、5 分钟、60 秒）集中在一个常量文件，注释写需求编号 | 评审 |
