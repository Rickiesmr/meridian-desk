---
group: 工程规范
num: "12"
title: 打包、安装与更新规范
summary: 桌面软件没有服务器部署，这份规范管安装包、系统服务注册、签名、自动更新和回滚。替代 Web 栈的 Docker 部署规范。
---

## 流程图

```mermaid
flowchart LR
    A["CI 构建三个组件"]:::start --> B["打安装包<br/>Win：MSI　Mac：pkg"]:::step
    B --> C["自签名证书签名（D-09）"]:::step
    C --> D["安装：注册系统服务<br/>Win 服务 / Mac LaunchDaemon"]:::step
    D --> E["首次向导"]:::step
    E --> F(["实测清单通过才发布"]):::gate
```

## 规则

| 规则 | 执行方式 |
|---|---|
| Win 用 MSI（WiX），Mac 用 pkg；一个安装包装全部三个组件和 wintun.dll（原样分发，不改名） | 工具：打包脚本 + 文件白名单 |
| 安装包体积 Win、Mac 各不超过 200 MB（R-001） | 工具：CI 检查产物大小 |
| 用固定的自签名证书签名（D-09）；证书私钥只在 GitHub Actions 的加密密钥里，不进仓库 | 工具：gitleaks + 评审 |
| Win：组网服务注册为 Windows 服务，默认开机自启，取消后由 Meridian Desk 主界面按需启动；Mac：组网服务注册为 LaunchDaemon，主界面为登录项 | 验收测试（R-011、R-022） |
| 安装时检测 Tailscale 官方客户端，在运行就提示退出（D-11，只有 Windows；Mac 上能同时开着） | 验收测试 |
| 升级前保留配置和状态文件；新版本按 schema_version 迁移（database.md） | 组件测试 + 验收测试（R-014） |
| 每个版本都能回到上一版：保留上一版安装包，降级时配置文件只读不写（database.md） | 发布清单 |
| 发布前在真机上跑一遍 `specs/` 里的实测清单（Win 本机、用户的 Mac），结果写进 evidence.md | 评审（核验台“代码”阶段） |
| 运维手册 `docs/system/runbook.md`：安装、升级、回滚、日志位置、常见故障（中继、黑屏、权限丢失、过期） | 评审 |
| 崩溃日志只存在本机；1→2 阶段要收集时先征得本人同意（演进路线） | 评审 |
