---
group: 需求
num: 004
title: 内部代号改名 · 实测记录
summary: 本机（Windows）编译、单元测试、验收测试、安装包和设置文件迁移的实测；Mac 和真机升级待用户装。
order: 2.5
---

| 项 | 结果 | 怎么验的 |
|---|---|---|
| 三个组件按新名字编译 | 通过 | 组网服务 `go build ./...`、推流 `tools/build/sunshine.sh`、主界面 `tools/build/moonlight.cmd`（2026-12-12，本机） |
| 单元测试 | 通过 | `go test ./...`（含 T-R402-1 数据目录迁移、T-R402-3 旧防火墙规则名、T-R404-1～3 新旧协议名互通） |
| 检查脚本 | 通过 | `python tools/check/all.py`；补丁检查认新旧两种标记 |
| 验收测试 | 144 通过、2 待实现（Mac 安装包相关）、修好后 0 失败 | `python tools/test.py`；唯一失败的 T-R001-1 是旧安装包（onedesk 名字）还在 dist 里，打出 0.1.34 安装包后单独重跑通过 |
| Win 安装包 | 通过 | `dist/Meridian-Desk-0.1.34-win-x64.msi`，签名 `CN=OneDesk Release`；T-R001-1 读安装包表：`meridiandesk-svc.exe` 注册成自动启动服务、`meridiandesk-host.exe`、`meridiandesk.exe --agent` 开机自启都在 |
| 主界面设置文件迁移（R-406） | 通过 | 验收测试跑主界面时，本机 `%APPDATA%\onedesk\onedesk.ini` 被抄到 `%APPDATA%\meridiandesk\meridiandesk.ini`，两个文件哈希一致（只比了大小和哈希，没看内容：里面有客户端证书）。这份是测试抄出来的，已删掉，让用户真升级时再抄最新的 |
| 防窥画面代码 | 通过 | 单独渲染 `CodeRain.qml` 1600×900 截图 `evidence/2026-12-12-privacy-code.png`：两列、带行号、不重叠 |
| Mac 编译与钥匙串迁移（T-R403-2） | 通过 | 用户 Mac 上 `go test ./pairing ./cmd/meridiandesk-svc ./node`（旧名字写的推流身份读得到并抄到新名字下、数据目录迁移、协议互通）；`dist/Meridian-Desk-0.1.34-mac-arm64.pkg` 打包成功：版本 0.1.34，包标识仍是 `com.onedesk.meridian` / `com.onedesk.host`，程序是 `meridiandesk-svc`、`meridiandesk-host`，`codesign --verify --deep --strict` 通过，令牌已编进，安装前脚本含旧登记的卸载；T-R001-1、T-R001-2 读两个安装包都通过 |
| 真机升级 | 待用户 | Win 0.1.33 → 0.1.34、Mac → 0.1.34，在设置里更新后不用重新登录，设备和配对都在，互相能控制 |
