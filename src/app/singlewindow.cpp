// 主窗口每个用户只开一个（meridiandeskui.h 的 claimMainWindow；2026-12-11 用户反馈“每次安装完后，打开软件会重复打开两次”）：
// 升级时组网服务看到版本变了会自己重开主界面（R-028，src/svc/node/reopen.go），安装向导最后一页的「打开软件」又开一个；
// 后台模式通知上点“去更新”（AgentModel::openSettings）主窗口已开着时也会多开。后开的那个把要去的页面转给已开的、叫它到前面，自己退出。
// 占位置用用户临时目录里的锁文件（同 meridiandeskui.cpp 后台模式的做法：进程退出、崩溃后自动失效），
// 后来者用本机套接字（Win 命名管道）把要去的页面发给先开的那个。管道名是全机共享的，按临时目录（每个用户不同）取摘要，
// 快速切换用户时两个用户的主窗口互不干扰。放弃“后来者找到窗口句柄直接 SetForegroundWindow”：切不了页面，Mac 上也没有。
#include "meridiandeskui.h"

#include "session/sessionlink.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QEvent>
#include <functional>
#include <QProcess>
#include <QDebug>
#include <QDir>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QQmlProperty>
#include <QThread>
#include <QWindow>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#endif

namespace meridiandesk::ui {

  namespace {

    QString serverName() {
      return QStringLiteral("meridiandesk-main-") +
             QString::fromLatin1(QCryptographicHash::hash(QDir::tempPath().toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
    }

#ifdef Q_OS_MACOS
    /// Mac 后台模式听“一起退出”的本机套接字名（同 serverName，按用户临时目录区分）
    QString agentServerName() {
      return QStringLiteral("meridiandesk-agent-") +
             QString::fromLatin1(QCryptographicHash::hash(QDir::tempPath().toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
    }

    /// 只认用户发出的退出：Command+Q、程序坞「退出」由系统送来，是 spontaneous 的 Quit 事件；
    /// 代码里调 QCoreApplication::quit()（单窗口让位、菜单栏退出时关主窗口）送的不是，不拦
    class UserQuitFilter : public QObject {
    public:
      UserQuitFilter(QObject *parent, std::function<bool()> onQuit) : QObject(parent), m_onQuit(std::move(onQuit)) {}
      bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::Quit && event->spontaneous()) {
          return m_onQuit();
        }
        return QObject::eventFilter(watched, event);
      }

    private:
      std::function<bool()> m_onQuit;
    };
#endif

    /// 先开的主窗口收到后来者：到前面来，要去的页面是 settings 时切过去（Shell.qml 的 view）
    void bringForward(QQmlApplicationEngine &engine, const QString &view) {
      auto *window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QWindow *>(engine.rootObjects().first());
      if (!window) {
        return;  // 还没加载完，加载完自己就会显示
      }
      if (view == QStringLiteral("settings")) {
        if (auto *shell = window->findChild<QObject *>(QStringLiteral("shell"))) {
          QQmlProperty::write(shell, QStringLiteral("view"), view);
        }
      }
      if (window->visibility() == QWindow::Minimized || !window->isVisible()) {
        window->showNormal();
      }
      window->raise();
      window->requestActivate();
    }

  }  // namespace

  bool quitMainWindow() {
    QLocalSocket socket;
    socket.connectToServer(serverName());
    if (!socket.waitForConnected(500)) {
      return false;
    }
    socket.write("quit\n");
    socket.waitForBytesWritten(1000);
    socket.disconnectFromServer();
    return true;
  }

#ifdef Q_OS_MACOS
  // 2026-12-14 用户：“command+q 无法退出软件，包括后台也要退出”。Mac 用户按 Command+Q 就是要整个程序退出；
  // 原来只退主窗口，后台模式（launchd 拉起、提示条等窗口不许关）还在，App 一直“开着”，也拖不进废纸篓。
  // 和菜单栏「退出」一样：后台模式正常退出，launchd 不再拉起，组网服务 10 秒后停推流（node.Options.HostFollowsAgent）。
  // 不弹确认：Command+Q 是用户明确要退出（菜单栏「退出」有确认框，写明退出后不能被远程控制）。
  void quitAgentWithMainWindow() {
    qApp->installEventFilter(new UserQuitFilter(qApp, [] {
      QLocalSocket socket;
      socket.connectToServer(agentServerName());
      if (socket.waitForConnected(500)) {
        socket.write("quit\n");
        socket.waitForBytesWritten(1000);
        socket.disconnectFromServer();
        qInfo() << "meridiandesk: Command+Q，叫后台模式一起退出";
      }
      QCoreApplication::exit(0);  // 不等 Qt 挨个关窗口：正在控制别人时主窗口不许关，退出会被取消（specs/006 R-608）
      return true;
    }));
  }

  void quitAgentNow() {
    quitMainWindow();
    qInfo() << "meridiandesk: 后台模式退出（菜单栏或 Command+Q）";
    // 用 exit 不用 quit：Qt 6 的 quit 先关所有窗口，提示条、允许弹窗不许关（onClosing 拒绝），退出会被取消
    QCoreApplication::exit(0);  // 返回 0：launchd 不再拉起（service_darwin.go keepUnlessQuit）
  }

  void listenForQuitAll(QObject *parent) {
    qApp->installEventFilter(new UserQuitFilter(parent, [] {
      quitAgentNow();  // 后台模式在前台时（点过通知、浮窗）用户按 Command+Q
      return true;
    }));
    auto *server = new QLocalServer(parent);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(agentServerName());  // 崩溃留下的套接字文件
    if (!server->listen(agentServerName())) {
      qWarning() << "meridiandesk: 后台模式听“一起退出”失败" << server->errorString();
      return;
    }
    QObject::connect(server, &QLocalServer::newConnection, parent, [server] {
      while (QLocalSocket *socket = server->nextPendingConnection()) {
        QObject::connect(socket, &QLocalSocket::readyRead, socket, [socket] {
          if (socket->canReadLine() && QString::fromUtf8(socket->readLine()).trimmed() == QStringLiteral("quit")) {
            socket->disconnectFromServer();
            quitAgentNow();
          }
        });
        QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
      }
    });
  }
#endif

  void ensureAgentRunning() {
    if (app::SessionLink::isSessionProcess()) {
      return;  // 主程序拉过了
    }
    // 后台模式占着用户临时目录里的锁（meridiandeskui.cpp runAgent）；占得上就说明没有，马上放开、拉一个
    QLockFile probe(QDir::temp().filePath(QStringLiteral("meridiandesk-agent.lock")));
    if (!probe.tryLock(0)) {
      return;
    }
    probe.unlock();
    qInfo() << "meridiandesk: 这个会话没有后台模式（托盘菜单退出过），拉一个";
    QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--agent")});
  }

  bool claimMainWindow(QQmlApplicationEngine &engine) {
    if (app::SessionLink::isSessionProcess()) {
      return true;  // 画面进程（specs/006）不是主窗口，不占位置、不让位
    }
    static QLockFile lock(QDir::temp().filePath(QStringLiteral("meridiandesk-main.lock")));
    const QString view = qEnvironmentVariable("MERIDIANDESK_START_VIEW", QStringLiteral("devices"));
    if (!lock.tryLock(0)) {
#ifdef Q_OS_WIN
      // 后来者是用户点出来的，有权把前台交出去；不放权的话先开的那个只会在任务栏上闪
      AllowSetForegroundWindow(ASFW_ANY);
#endif
      // 先开的那个占了位置后马上开始听，但可能还在启动：最多等 5 秒
      for (int i = 0; i < 25; ++i) {
        QLocalSocket socket;
        socket.connectToServer(serverName());
        if (socket.waitForConnected(200)) {
          socket.write(view.toUtf8() + '\n');
          socket.waitForBytesWritten(1000);
          socket.disconnectFromServer();
          qInfo() << "meridiandesk: 主窗口已经开着，叫它到前面后退出";
          return false;
        }
        if (lock.tryLock(0)) {
          break;  // 占着位置的那个刚退出，这次由自己开
        }
        QThread::msleep(200);
      }
      if (!lock.isLocked()) {
        // 锁被占着却始终连不上（卡死的旧进程）：照常再开一个，好过点了没反应
        qWarning() << "meridiandesk: 连不上已开的主窗口，照常打开";
        return true;
      }
    }
    auto *server = new QLocalServer(&engine);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(serverName());  // Mac 上崩溃留下的套接字文件
    if (!server->listen(serverName())) {
      qWarning() << "meridiandesk: 主窗口单实例监听失败" << server->errorString();
      return true;
    }
    QObject::connect(server, &QLocalServer::newConnection, &engine, [server, &engine] {
      while (QLocalSocket *socket = server->nextPendingConnection()) {
        QObject::connect(socket, &QLocalSocket::readyRead, &engine, [socket, &engine] {
          if (socket->canReadLine()) {
            const QString what = QString::fromUtf8(socket->readLine()).trimmed();
            socket->disconnectFromServer();
            if (what == QStringLiteral("quit")) {
              qInfo() << "meridiandesk: 托盘菜单要求主窗口退出";
              // 用 exit 不用 quit：quit 先挨个关窗口（藏着的也关），正在控制别人时主窗口不许关（MainWindow.qml），退出就被取消。
              // 画面进程发现套接字断了会自己结束会话、退出（托盘菜单的确认框写明会断开）
              QCoreApplication::exit(0);
            } else {
              bringForward(engine, what);
            }
          }
        });
        QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
      }
    });
    return true;
  }

}  // namespace meridiandesk::ui
