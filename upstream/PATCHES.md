# 上游补丁登记

规范见 `docs/standards/upstream.md`。`tools/check/upstream_patches.py` 按「基线」表找出基线之后我们加的提交，没登记在这里的会让检查失败。

## 基线

| 名字 | 标签 | 上游仓库 |
|---|---|---|
| tailscale | `v1.106.4` | https://github.com/tailscale/tailscale |
| sunshine | `v2026.914.233613` | https://github.com/SunshineStream/Sunshine |
| moonlight-qt | `v6.2.0` | https://github.com/moonlight-stream/moonlight-qt |

骨架阶段子模块直接指向官方仓库的基线标签。第一次需要改上游时，再在 GitHub 上建分叉（`onedesk` 分支），把子模块地址换成分叉，并在这里登记。

**现状（2026-12-09）**：GitHub 分叉还没建（等用户定）。补丁提交在本机子模块的 `onedesk` 分支上，同时用 `git format-patch` 导出到 `upstream/patches/<名字>/`，随主仓库推送；主仓库的子模块指针仍指基线标签（指向没推送的提交会让 CI 和别人克隆失败）。
在别的电脑上恢复：进子模块 `git checkout -b onedesk <基线标签> && git am ../patches/<名字>/*.patch`。

## 补丁

| 组件 | 提交 | 标题 | 为什么（需求 / ADR） | 能否随上游丢弃 |
|---|---|---|---|---|
| sunshine | `onedesk: host-authorize-hook 推流授权挂钩接组网服务（hostctl）`（`upstream/patches/sunshine/0001-host-authorize-hook.patch`） | TLS 校验和开流改问组网服务；推流服务端身份由组网服务下发、不落盘；kick / 指令流断开断开会话；会话结束回报；不开网页管理界面。逻辑在 `src/host/` | 单向门 U-2、U-4、U-11；第 4 步 F1、F2；实验 E5、E10 | 否（依赖我们的组网服务） |
