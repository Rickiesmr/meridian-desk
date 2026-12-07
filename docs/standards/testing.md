---
group: 工程规范
num: "03"
title: 测试规范
summary: 测试分验收、组件、单元三层；Go 用 go test，C++ 用 Catch2/上游现有框架，QML 用 Qt Quick Test；真机实测证据另写 evidence.md。一条命令 `python tools/test.py` 跑全部。
---

## 流程图

```mermaid
flowchart LR
    A["验收标准"]:::start --> B["验收测试<br/>两台真机或本机双实例"]:::step
    B --> C["组件测试<br/>服务、推流、界面各自"]:::step
    C --> D["单元测试<br/>纯函数、协议编解码"]:::step
    D --> E(["python tools/test.py 全绿"]):::gate
```

## 分层

| 层 | 测什么 | 工具 | 例子 |
|---|---|---|---|
| 验收 | 一条验收标准从界面到对端的效果 | Python 驱动脚本 + 本机起两个实例（不同组网节点）；涉及真机的写进 evidence.md 手工实测 | T-R005-1 同账号点击 5 秒内出画面 |
| 组件 | 组网服务、推流进程、主界面各自对外的行为 | Go `go test`（组网服务，含假的 tailscaled LocalAPI）；C++ 上游已有测试框架；QML 用 Qt Quick Test | 守护：推流进程 30 秒内退出算一次失败 |
| 单元 | 纯函数和协议编解码 | Go `go test`；C++ Catch2 | 设备间协议版本兼容判断 |
| 性质 | 输入范围大的函数（协议解析、版本比较） | Go `testing/quick` 或 rapid | 任意字节流不让解析崩溃 |

## 规则

| 规则 | 执行方式 |
|---|---|
| 一条命令跑全部：`python tools/test.py`（依次跑 Go、C++、QML 测试，只跑 `src/` 和补丁相关的） | 工具：CI 和 devflow 的 test_cmd |
| 测试名用业务语言，带需求编号：`TestDaemon_R009_ThreeFailuresInFiveMinutesMarksAbnormal` | 评审 |
| 只测外部能观察到的行为（进程是否被拉起、界面显示什么、协议回了什么），不测内部函数调用顺序 | 评审 |
| 时间相关的逻辑（10 秒、30 秒、5 分钟、60 秒）用可注入的时钟，测试里不真等 | 评审 + 测试运行时间超过 60 秒报警 |
| 不依赖真实 Tailscale 账号：组件测试用假的 LocalAPI；需要真账号的只在 evidence 实测里做 | 工具：CI 不提供任何 Tailscale 密钥 |
| 第 2 步写好的验收测试锁定后不改；确需修改先问用户 | 工具：devflow hook（tests_locked） |
| 单测全绿不算完成；每条验收标准要有真机实测证据（截图、日志）写进 `specs/NNN/evidence.md` | 评审（核验台“代码”阶段要求 evidence） |
