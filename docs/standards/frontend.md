---
group: 工程规范
num: "05"
title: 主界面开发规范（QML / C++）
summary: 主界面 meridiandesk 基于 moonlight-qt 分叉，Qt 6.11 QML + C++。规定目录、组件分层、状态归属、和组网服务通信的方式。
---

## 流程图

```mermaid
flowchart LR
    A["页面 QML<br/>src/ui/pages"]:::step --> B["业务组件<br/>src/ui/<模块>"]:::step
    B --> C["基础组件<br/>src/ui/base（设计系统）"]:::step
    A --> D["C++ 视图模型<br/>src/app/<模块>"]:::step
    D --> E["IPC 客户端<br/>src/app/ipc（契约生成）"]:::step
    E --> F["组网服务"]:::start
```

## 目录

| 路径 | 内容 |
|---|---|
| `src/ui/base/` | 设计系统基础组件（按钮、状态标签、开关、列表行、弹窗……），只依赖 `Theme` |
| `src/ui/<模块>/` | 业务组件，模块名同功能地图：`devices`、`share`、`host`、`session`、`wizard` |
| `src/ui/pages/` | 页面：设备、分享管理、本机设置、首次向导 |
| `src/ui/Theme.qml` | 由 `tools/gen_theme.py` 从 tokens.json 生成，不手改 |
| `src/app/<模块>/` | C++ 视图模型（暴露给 QML 的对象），每个模块一个 |
| `src/app/ipc/` | 和组网服务通信的客户端，从 `src/protocol/` 的契约生成 |

## 规则

| 规则 | 执行方式 |
|---|---|
| 页面只能用业务组件和基础组件；业务组件之间不跨模块引用，共用的下沉到 `base/` | 工具：`tools/check/qml_imports.py` |
| QML 不直接发网络请求，也不直接读写文件；数据只从 C++ 视图模型来 | 工具：qml_imports.py 禁止 `XMLHttpRequest`、`FileIO` 类用法 |
| 视图模型只通过 `src/app/ipc/` 和组网服务通信，不自己拼请求 | 工具：clang-tidy 自定义检查 / include 规则 |
| 一个 QML 文件超过 200 行就拆 | 工具：qml_imports.py 统计行数报警 |
| QML 用 `qmllint` 零警告；C++ 用 clang-format（仓库根 `.clang-format`）和 clang-tidy | 工具：提交前检查 |
| 组件属性写类型（`property int`，不用 `var`，除非是 JS 对象）并写注释 | 工具：qmllint + comments.py |
| 界面文字集中在 `src/ui/i18n/zh_CN.ts`，代码里用 `qsTr()` 包起来（为以后多语言留缝，第一阶段只有中文） | 工具：qmllint 的未翻译字符串检查 |
| 串流窗口沿用 moonlight-qt 的 SDL 窗口；我们只改它的工具条和进出动画 | 评审（上游规范：改动做成补丁） |
