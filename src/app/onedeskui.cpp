// 主界面入口函数的实现（onedeskui.h）。
#include "onedeskui.h"

#include <QDebug>
#include <QDir>
#include <QLockFile>
#include <QQmlApplicationEngine>
#include <QQmlEngine>
#include <QUrl>
#include <QWindow>

#include "agent/agentmodel.h"
#include "host/captureguard.h"
#include "devices/devicesmodel.h"
#include "host/hostmodel.h"
#include "session/sessionmodel.h"
#include "wizard/wizardmodel.h"
#ifdef ONEDESK_VNC
#include "vnc/vncsession.h"
#include "vnc/vncview.h"
#endif

namespace onedesk::ui {

  void registerTypes() {
    qmlRegisterSingletonType(QUrl("qrc:/onedesk/Theme.qml"), "onedesk.theme", 1, 0, "Theme");
    qmlRegisterType<app::DevicesModel>("onedesk.app", 1, 0, "DevicesModel");
    qmlRegisterType<app::AgentModel>("onedesk.app", 1, 0, "AgentModel");
    qmlRegisterType<app::HostModel>("onedesk.app", 1, 0, "HostModel");
    qmlRegisterType<app::WizardModel>("onedesk.app", 1, 0, "WizardModel");
#ifdef ONEDESK_VNC
    // 内置 VNC 查看器只在 Win 版里有（onedesk.pri）；Mac 版不会走到 builtin_vnc
    qmlRegisterType<app::VncSession>("onedesk.vnc", 1, 0, "VncSession");
    qmlRegisterType<app::VncView>("onedesk.vnc", 1, 0, "VncView");
#endif
    // 一个进程只有一次连接、一个串流窗口，所以连接状态是单例
    qmlRegisterSingletonInstance("onedesk.app", 1, 0, "SessionModel", new app::SessionModel(QCoreApplication::instance()));
  }

  bool isAgentMode(const QStringList &args) {
    return args.contains("--agent");
  }

  int runAgent(QGuiApplication &app) {
    // 每个用户会话只留一个后台模式：Win 刚登录时组网服务先拉一个（赶提示条 3 秒补出，D-16），系统的登录自启随后再拉一个，
    // 两个都订阅就会画两条提示条。锁文件在用户自己的临时目录里，进程退出（含崩溃）后锁自动失效。
    QLockFile single(QDir::temp().filePath("onedesk-agent.lock"));
    if (!single.tryLock(0)) {
      qInfo() << "onedesk: 这个会话已经有后台模式在跑，退出";
      return 0;
    }
    registerTypes();
    app.setQuitOnLastWindowClosed(false);  // 提示条收起时窗口全隐藏，进程要继续等下一次会话
    QQmlApplicationEngine engine;
    engine.load(QUrl("qrc:/onedesk/host/AgentRoot.qml"));
    if (engine.rootObjects().isEmpty()) {
      return 1;
    }
    if (auto *banner = qobject_cast<QWindow *>(engine.rootObjects().first())) {
      app::excludeFromCapture(banner);  // 显示前就设好，第一帧起就不进推流画面（T-R012-3）
    }
    return app.exec();
  }

  QString homeView() {
    return "qrc:/onedesk/pages/DevicesPage.qml";
  }

}  // namespace onedesk::ui
