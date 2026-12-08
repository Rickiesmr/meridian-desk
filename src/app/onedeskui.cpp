// 主界面入口函数的实现（onedeskui.h）。
#include "onedeskui.h"

#include <QQmlApplicationEngine>
#include <QQmlEngine>
#include <QUrl>

#include "agent/agentmodel.h"
#include "devices/devicesmodel.h"
#include "host/hostmodel.h"
#include "session/sessionmodel.h"
#include "wizard/wizardmodel.h"

namespace onedesk::ui {

  void registerTypes() {
    qmlRegisterSingletonType(QUrl("qrc:/onedesk/Theme.qml"), "onedesk.theme", 1, 0, "Theme");
    qmlRegisterType<app::DevicesModel>("onedesk.app", 1, 0, "DevicesModel");
    qmlRegisterType<app::AgentModel>("onedesk.app", 1, 0, "AgentModel");
    qmlRegisterType<app::HostModel>("onedesk.app", 1, 0, "HostModel");
    qmlRegisterType<app::WizardModel>("onedesk.app", 1, 0, "WizardModel");
    // 一个进程只有一次连接、一个串流窗口，所以连接状态是单例
    qmlRegisterSingletonInstance("onedesk.app", 1, 0, "SessionModel", new app::SessionModel(QCoreApplication::instance()));
  }

  bool isAgentMode(const QStringList &args) {
    return args.contains("--agent");
  }

  int runAgent(QGuiApplication &app) {
    registerTypes();
    app.setQuitOnLastWindowClosed(false);  // 提示条收起时窗口全隐藏，进程要继续等下一次会话
    QQmlApplicationEngine engine;
    engine.load(QUrl("qrc:/onedesk/host/AgentRoot.qml"));
    if (engine.rootObjects().isEmpty()) {
      return 1;
    }
    return app.exec();
  }

  QString homeView() {
    return "qrc:/onedesk/pages/DevicesPage.qml";
  }

}  // namespace onedesk::ui
