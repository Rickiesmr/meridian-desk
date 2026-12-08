# 实验 E8：分享后两边能看到什么

要回答的问题和用法见 `dump_e8.py` 开头。结论回写 `specs/001-一体化远控/design.md`（「关键流程」的分组、收回分享两段，「风险与未决问题」E8）和 `docs/system/risk-register.md` RK-10。

## 需要准备

- 电脑 X：这台 Windows（主人 alice 的账号，已登录 Tailscale）。
- 电脑 B：第二台电脑，用**另一个** Tailscale 账号（bob）登录官方 Tailscale 客户端。没有第二台电脑时，Mac 登录第二个账号也行（E8 做完再换回来）。
- 两台都装 Python 3，把本目录拷到 B 上（或在 B 上 `git clone` 仓库）。

## 步骤（每步后面括号里是谁做）

1. 分享前，两边各跑一次：`python dump_e8.py before`（你在 B 上跑；X 上我跑）。
2. 在 X 的 Tailscale 后台（login.tailscale.com → Machines → X → Share）把 X 分享给 bob 的邮箱；bob 在邮件或后台里接受（你）。
3. 在 B 上：`tailscale ping <X 的 100.x 地址>`，让 B 和 X 之间真的有流量（你）。
4. 两边各跑：`python dump_e8.py shared <对方的 100.x 地址>`（X 上我跑，带 B 的地址；B 上你跑，带 X 的地址）。
5. 在后台收回分享（Machines → X → Share → 移除 bob）（你），等 10 秒。
6. 两边各跑：`python dump_e8.py revoked <对方的 100.x 地址>`。
7. 把 B 上生成的 `result-<B 的电脑名>.md` 发给我（文件里的邮箱已经打码）。

## 判定

| 问题 | 设计能用的条件 | 不行时的退路 |
|---|---|---|
| X 能不能看到 bob 的节点 | shared 阶段 X 的表里有 B，且 `ShareeNode` 为 True | 改成 bob 请求控制时登记（design.md 已写的退路） |
| WhoIs | shared 阶段 X 对 B 的地址 WhoIs 得到 bob 的用户编号 | 没有退路：准入只认 WhoIs，要重新设计，回第 3 步 |
| “分享给我的”字段 | B 的表里 X 的 `AltSharerUserID` 不为空（或 `UserID` 不是 B 自己） | 用 `UserID != 本机用户` 判断 |
| 收回分享检测 | revoked 阶段 X 的表里没有 B、B 的表里没有 X | 靠 bob 下一次请求时 WhoIs 失败来发现 |
