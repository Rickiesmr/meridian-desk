---
group: 工程规范
num: "02"
title: 上游源码合并规范
summary: 三个上游（Sunshine、moonlight-qt、tailscale）怎么放、怎么改、怎么跟更新。本项目特有，替代 Web 栈的“前端规范”位置之一；依据 ADR 0001 的 D-S2-1、D-S2-2。
---

## 流程图

```mermaid
flowchart TD
    A["要改一个功能"]:::start --> B{"能放在 src/ 自有模块<br/>通过扩展点接入吗"}:::decide
    B -->|能| C["写在 src/"]:::step
    B -->|不能| D["在上游分叉的 onedesk 分支<br/>加一个最小补丁提交"]:::branch
    D --> E["补丁清单 PATCHES.md 记一行"]:::step
    C --> F(["提交前检查"]):::gate
    E --> F
    G["上游发新稳定版"]:::start --> H["onedesk 分支变基到新版"]:::step
    H --> I["跑全部测试和实测清单"]:::step
```

## 目录

| 路径 | 是什么 |
|---|---|
| `upstream/sunshine/` | git 子模块，我们的 Sunshine 分叉，分支 `meridiandesk` |
| `upstream/moonlight-qt/` | git 子模块，我们的 moonlight-qt 分叉，分支 `meridiandesk` |
| `upstream/tailscale/` | git 子模块，我们的 tailscale 分叉，分支 `meridiandesk` |
| `upstream/PATCHES.md` | 每个补丁提交一行：上游、提交、为什么、对应需求或 ADR、能否回馈上游 |
| `src/` | 我们自己写的代码，按模块分目录（见 backend.md、frontend.md） |

## 规则

| 规则 | 执行方式 |
|---|---|
| 新功能先考虑写在 `src/`，只有改不到时才动上游 | 评审 |
| 对上游的改动一个提交只做一件事，提交信息以 `meridiandesk:` 开头 | 工具：`tools/check/upstream_patches.py` |
| 每个补丁提交都登记在 `upstream/PATCHES.md`，没登记的提交让检查失败 | 工具：`tools/check/upstream_patches.py` |
| 不对上游做格式化、重命名这类大面积改动（会让变基冲突暴增） | 工具：补丁检查对单个提交改动行数超过 300 行报警；评审 |
| 我们的 lint、注释、令牌检查只管 `src/` 和补丁新增的行，不管上游原有代码 | 工具：检查脚本的路径范围 |
| 子模块只指向上游稳定版之上的 `meridiandesk` 分支，不指向上游 master | 工具：CI 检查子模块提交是否在 `meridiandesk` 分支上 |
| 补丁提交总数每季度复查，超过 60 个评估把哪些挪回 `src/` | 评审（季度） |
| 上游发安全修复 14 天内变基发布（演进路线） | 评审；CI 每周检查上游新版本并开提醒 |
| 不打包上游依赖里非开源的部分（Sunshine 的 Virtual HID broker 和驱动） | 工具：打包脚本的文件白名单 |

## 变基步骤

1. 拉上游新稳定版标签；
2. `git rebase --onto <新标签> <旧标签> meridiandesk`，逐个解决冲突，冲突处的 `meridiandesk:` 注释说明为什么改；
3. 能被上游新功能替代的补丁直接丢掉，在 PATCHES.md 标“已丢弃，原因”；
4. 跑全部测试和 evidence 实测清单；
5. 更新 ADR 0001 的版本表。
