---
name: admission-model-check
description: 重跑一体远控被控端“准入状态机”的穷举模型检查（第 4 步）。改了 src/svc/admission/、hostctl.proto 或 ipc.proto 里提示条、踢人相关的消息、推流授权补丁、或 design.md 的状态图之后用；也用于审查这些改动前确认规则仍然守住。
---

# 准入状态机模型检查

## 覆盖什么

模型 `specs/001-一体化远控/verification/admission_model.py` 对应这些设计和代码（第 5 步实现后，代码要和模型的每一步对上）：

- 准入状态机：`design.md`「状态图」（空闲 / 询问中 / 等提示条 / 会话中 / 宽限 / 收尾中），代码在 `src/svc/admission/`；
- 提示条：`ipc.proto` 的 `WatchHost`（`show_banner`、`hide_banner`）和 `ReportBannerShown`（只认当前 `request_id` 和 `show_seq`）；
- 控制台例外：`admission` 的 `ConsoleChanged`（锁屏 / 登录界面放行不等提示条，回到普通桌面限 1 秒 / 3 秒补出），系统侧在 `src/svc/guard/`；
- 推流进程：`hostctl.proto` 的 `AuthorizeStream`、`StreamEnded`、`Commands`（流断开就断开全部客户端）、`Kicked`；
- 规则：R-003、R-006 第 2～5 条、R-012、单向门 U-4、D-16。

## 一条命令重跑

```
python specs/001-一体化远控/verification/run_all.py
```

退出码 0 才算通过。它并行跑 14 项，整体约 10 分钟（九种故障合计约 4690 万个状态，最大一项“注销”约 1350 万），内存每项两三 GB，同时跑要二十几 GB：

1. 当前设计 × 九种故障（断网、后台模式退出、收回分享、关允许被控、组网服务崩溃、消息重复送达、锁屏再解锁、注销到登录界面再登录、主人拨一次某人的总是允许）：规则全部守住、每个状态都能回到空闲；
2. 修复 F1、F2、F4、F5 各关掉一个：模型必须报出对应的问题（证明检查没空转）；
3. 故意改坏（允许后不等提示条就放行）：必须报错。

单独看一种情况：`python specs/001-一体化远控/verification/admission_model.py --fault=crash`，加 `--fix=F1,F4` 只开列出的修复（`--fault=lock`、`--fault=logout` 看锁屏、注销）、`--mutate` 故意改坏、`--tries=1` 缩小规模。

## 跑出反例时：真问题还是模型写错

1. 把输出的最短路径逐步对到设计：每一步是 `events()` 里一个 `emit`，名字就是设计里的动作（“推流进程踢掉 X”= `HostCommand.kick_client_cert_sha256` 被执行）。
2. 有一步在真实系统里不可能发生（比如消息在同一条连接里乱序、一个协程里的两步被拆开），是模型写错：改模型，并在 design.md「状态机验证」写明改了哪条假设。
3. 每一步都可能发生，就是真问题：照原样写进 design.md（路径用业务话），不放宽 `check()` 里的规则；要改需求先问用户。
4. 每条反例都要在真代码上按步骤重放成并发测试（`tests/acceptance/test_concurrency.py`，spec.md 的 T-C4-*）；重放不出来，先怀疑模型。

## 改了设计怎么办

1. 先改模型里对应的那一步（`events()` 里每个 `emit` 是设计里一个不可分割的操作），再改设计和代码；
2. 不许为了通过而放宽 `check()` 里的规则；规则要改先回 spec.md 问用户；
3. 跑出反例时，把最短路径用业务话写进 `design.md`「状态机验证」，并补一条并发测试（`spec.md`「第 5 步补的测试」）。

## 最后核对

- 同步到的提交：K-06 的提交（2026-12-10，`git log -1 -- .claude/skills/admission-model-check/SKILL.md` 就是它）。那时 `src/svc/admission/machine.go` 和模型逐步对上：例外、`show_seq`、补出计时（K-05），分享管理页拨总是允许 `AlwaysSet`（K-06，故障 `toggle`）都在模型里。收回分享在真代码里要等 5 秒确认（`node/share.go`），模型里 `ShareRevoked` 是一步，等待只是把这一步推后，不改模型。
- 上面列的文件在这个提交之后改过，就要重新对一遍模型；确认模型仍然描述新代码后，才更新这里的日期。
- 在真代码上故意改坏也做过（K-05）：把 `machine.go` 改成不等“已踢掉”、不核对回报编号，T-C4-1、T-C4-3 分别变红；删掉登录界面例外，T-R011-1 变红。
