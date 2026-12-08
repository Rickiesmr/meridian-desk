// 主界面挂进 moonlight-qt 的入口（补丁 ui-home 在 moonlight 的 main.cpp 里只调这几个函数，design.md 3b、ADR 0001 D-S2-5）。
// 两种运行方式：普通启动是设备列表窗口；带 --agent 是后台模式（开机自启，只显示被控提示条，K-03 起加允许弹窗）。
#pragma once

#include <QGuiApplication>
#include <QString>
#include <QStringList>

namespace onedesk::ui {

  /// 注册给 QML 用的类型：onedesk.theme（Theme 单例）、onedesk.app（视图模型）。在加载任何 QML 之前调。
  void registerTypes();

  /// 命令行里有 --agent：以后台模式运行
  bool isAgentMode(const QStringList &args);

  /// 后台模式：不开主窗口，只加载提示条，跑到进程退出。返回值当进程退出码。
  int runAgent(QGuiApplication &app);

  /// 普通启动时主窗口的首页（替换 moonlight 的电脑列表）
  QString homeView();

}  // namespace onedesk::ui
