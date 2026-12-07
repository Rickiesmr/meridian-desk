# 上游补丁登记

规范见 `docs/standards/upstream.md`。`tools/check/upstream_patches.py` 按「基线」表找出基线之后我们加的提交，没登记在这里的会让检查失败。

## 基线

| 名字 | 标签 | 上游仓库 |
|---|---|---|
| tailscale | `v1.106.4` | https://github.com/tailscale/tailscale |
| sunshine | `v2026.914.233613` | https://github.com/SunshineStream/Sunshine |
| moonlight-qt | `v6.2.0` | https://github.com/moonlight-stream/moonlight-qt |

骨架阶段子模块直接指向官方仓库的基线标签。第一次需要改上游时，再在 GitHub 上建分叉（`onedesk` 分支），把子模块地址换成分叉，并在这里登记。

## 补丁

| 组件 | 提交 | 标题 | 为什么（需求 / ADR） | 能否随上游丢弃 |
|---|---|---|---|---|
| （暂无） | | | | |
