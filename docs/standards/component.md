---
group: 工程规范
num: "09"
title: 组件设计规范
summary: QML 组件分基础、业务、页面三层；命名、属性、状态归属和拆分规则。
---

## 流程图

```mermaid
flowchart TD
    A["页面<br/>src/ui/pages"]:::start --> B["业务组件<br/>DeviceRow、ConnectionPath…"]:::step
    B --> C["基础组件<br/>OdButton、OdStatus、OdSwitch…"]:::step
    C --> D["Theme 令牌"]:::step
```

## 规则

| 规则 | 执行方式 |
|---|---|
| 三层：基础组件（`src/ui/base/`，名字以 `Od` 开头，如 `OdButton`）、业务组件（`src/ui/<模块>/`，业务名词，如 `DeviceRow`、`ConnectionPath`）、页面（`src/ui/pages/`，以 `Page` 结尾） | 工具：qml_imports.py 检查命名和目录 |
| 组件名用名词，文件名和组件名一致 | 工具：qml_imports.py |
| 基础组件不含业务词，不调视图模型；业务组件可以读视图模型 | 工具：qml_imports.py |
| 状态归属：服务器状态（设备、会话、分享）在 C++ 视图模型；纯界面状态（展开、悬停）在组件内部 | 评审 |
| 属性写类型和注释；对外 `signal` 用过去式或动词（`connectRequested`） | 工具：qmllint + comments.py |
| 一个组件超过 200 行就拆 | 工具：qml_imports.py 报警 |
| 基础组件的每个状态（默认、悬停、按下、焦点、不可用、加载）都在样式页里有对应样子 | 评审（对照 styleguide.html） |
