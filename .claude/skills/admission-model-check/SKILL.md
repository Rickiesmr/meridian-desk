---
name: admission-model-check
description: 重跑一体远控被控端“准入状态机”的穷举模型检查（第 4 步）。改了 src/svc/admission/、hostctl.proto 或 ipc.proto 里提示条、踢人相关的消息、推流授权补丁、或 design.md 的状态图之后用；也用于审查这些改动前确认规则仍然守住。
---

# 准入状态机模型检查

## 覆盖什么

模型 `specs/001-一体化远控/verification/admission_model.py` 对应这些设计和代码（第 5 步实现后，代码要和模型的每一步对上）：

- 准入状态机：`design.md`「状态图」（空闲 / 询问中 / 等提示条 / 会话中 / 宽限 / 收尾中），代码在 `src/svc/admission/`；
- 提示条：`ipc.proto` 的 `WatchHost`（`show_banner`、`hide_banner`）和 `ReportBannerShown`（只认当前 `request_id`）；
- 推流进程：`hostctl.proto` 的 `AuthorizeStream`、`StreamEnded`、`Commands`（流断开就断开全部客户端）、`Kicked`；
- 规则：R-003、R-006 第 2～5 条、R-012、单向门 U-4、D-16。

## 一条命令重跑

```
python specs/001-一体化远控/verification/run_all.py
```

退出码 0 才算通过。它并行跑 10 项，整体约 5 分钟（六种故障合计约 1240 万个状态，最大一项“重复送达”约 410 万），内存每项一两 GB，十项同时跑要十几 GB：

1. 当前设计 × 六种故障（断网、后台模式退出、收回分享、关允许被控、组网服务崩溃、消息重复送达）：规则全部守住、每个状态都能回到空闲；
2. 修复 F1、F2、F4 各关掉一个：模型必须报出对应的问题（证明检查没空转）；
3. 故意改坏（允许后不等提示条就放行）：必须报错。

单独看一种情况：`python specs/001-一体化远控/verification/admission_model.py --fault=crash`，加 `--fix=F1,F4` 只开列出的修复、`--mutate` 故意改坏、`--tries=1` 缩小规模。

## 改了设计怎么办

1. 先改模型里对应的那一步（`events()` 里每个 `emit` 是设计里一个不可分割的操作），再改设计和代码；
2. 不许为了通过而放宽 `check()` 里的规则；规则要改先回 spec.md 问用户；
3. 跑出反例时，把最短路径用业务话写进 `design.md`「状态机验证」，并补一条并发测试（`spec.md`「第 5 步补的测试」）。

## 最后核对

- 最后一次全部通过：2026-12-08，基于提交 32a1c6d 之后的设计改动（本次第 4 步的提交）。
