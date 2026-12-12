---
group: 工程规范
num: "11"
title: 提交与发布规范
summary: 分支、提交信息、子模块、版本号、发布和回滚。代码托管在 GitHub 私有仓库，Win、Mac 安装包由 GitHub Actions 构建（D-S2-7）。
---

## 流程图

```mermaid
flowchart LR
    A["功能分支"]:::start --> B["提交前检查"]:::step
    B --> C["PR：CI 跑 Win + Mac 构建和测试"]:::step
    C --> D(["全绿才合并 main"]):::gate
    D --> E["打标签 vX.Y.Z"]:::step
    E --> F["CI 出 Win、Mac 安装包 + 源码包"]:::step
```

## 规则

| 规则 | 执行方式 |
|---|---|
| `main` 只接受 PR 合并；功能分支名 `r-003-share`、修复 `f-012-xxx` | 工具：GitHub 分支保护 |
| 提交信息：`类型(模块): 做了什么`，正文写为什么，引用需求编号；类型用 feat、fix、docs、test、refactor、build、upstream | 工具：commit-msg 检查（`tools/check/commit_msg.py`） |
| 一个提交只做一件事；改上游子模块的提交单独一个，类型 `upstream` | 评审 + upstream_patches.py |
| 合并前 CI 全绿：Win 构建、Mac 构建、全部测试、全部检查 | 工具：GitHub 分支保护的必需检查 |
| 版本号 `主.次.修订`；设备间协议版本单独管理（api.md） | 评审 |
| 每次发布在 `CHANGELOG.md` 写：版本、改动、已知问题、回滚办法 | 评审 |
| 发布产物：Win 安装包、Mac 安装包、对应提交的完整源码包（含子模块），满足 GPL（R-015） | 工具：发布工作流 |
| 不用 `git push --force` 改 main 的历史；子模块分叉的 `meridiandesk` 分支变基后用 `--force-with-lease`，并在 PATCHES.md 记录 | 评审 |
