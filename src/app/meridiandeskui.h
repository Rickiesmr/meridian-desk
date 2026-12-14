// 主界面挂进 moonlight-qt 的入口（补丁 ui-home 在 moonlight 的 main.cpp 里只调这几个函数，design.md 3b、ADR 0001 D-S2-5）。
// 两种运行方式：普通启动是设备列表窗口；带 --agent 是后台模式（开机自启，只显示被控提示条，K-03 起加允许弹窗）。
#pragma once

#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QString>
#include <QStringList>

namespace meridiandesk::ui {

  /// 注册给 QML 用的类型：meridiandesk.theme（Theme 单例）、meridiandesk.app（视图模型）。在加载任何 QML 之前调。
  void registerTypes();

  /// 命令行里有 --agent：以后台模式运行
  bool isAgentMode(const QStringList &args);

  /// 接上 0.1.33 及以前用内部代号 onedesk 时留下的东西（specs/004 R-402、R-403）：设置文件（含推流客户端证书，换了它
  /// 被控端的“总是允许”就认不出这台电脑）还没有新的时从旧位置抄一份；开发用的环境变量旧名字也认。
  /// 要在设好组织名、应用名之后、第一次读设置之前调用。
  void adoptLegacyNames();

  /// 后台模式：不开主窗口，只加载提示条，跑到进程退出。返回值当进程退出码。
  int runAgent(QGuiApplication &app);

  /// 普通启动时主窗口的首页（替换 moonlight 的电脑列表）：侧栏 + 设备页 / 本机设置（qrc:/meridiandesk/Shell.qml）
  QString homeView();

  /// 普通启动时的主窗口（替换 moonlight 的 main.qml）：一体远控自己的标题、窗口材质、侧栏，
  /// 并提供 moonlight 的串流页面要用的 window、stackView、toolBar、streamSegueErrorDialog（design.md「主界面对齐原型」）
  QString mainWindow();

  /// 加载主窗口之前调：决定用不用系统窗口材质（QML 里的 windowMaterial），要用时让窗口带透明通道
  void prepareMainWindow(QQmlApplicationEngine &engine);

  /// 主窗口每个用户只开一个：已经开着时叫它到前面并返回 false，调用方退出（singlewindow.cpp）
  bool claimMainWindow(QQmlApplicationEngine &engine);

  /// 托盘菜单「重启」「退出」时关掉本用户开着的主窗口（经 claimMainWindow 开的本机套接字发“quit”）。
  /// 返回 true 表示主窗口开着、已经叫它退出
  bool quitMainWindow();

  /// 主窗口启动时调：这个用户会话里没有后台模式（托盘菜单「退出」过）就拉一个，这台电脑才重新能被控
  void ensureAgentRunning();

#ifdef Q_OS_MACOS
  /// Mac 主窗口启动时调：Command+Q、程序坞「退出」时连后台模式一起退出（singlewindow.cpp）
  void quitAgentWithMainWindow();
  /// Mac 后台模式启动时调：听主窗口的“一起退出”，自己被 Command+Q 时也退出（singlewindow.cpp）
  void listenForQuitAll(QObject *parent);
  /// Mac 后台模式退出（菜单栏「退出」、Command+Q、主窗口叫它退出）：关主窗口、正常退出，launchd 不再拉起
  void quitAgentNow();
#endif

  /// 主窗口加载之后调：Windows 11 上给窗口铺 Mica 材质、标题栏跟随系统深浅色
  void decorateMainWindow(QQmlApplicationEngine &engine);

}  // namespace meridiandesk::ui
