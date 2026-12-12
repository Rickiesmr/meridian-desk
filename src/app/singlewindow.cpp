// 主窗口每个用户只开一个（meridiandeskui.h 的 claimMainWindow；2026-12-11 用户反馈“每次安装完后，打开软件会重复打开两次”）：
// 升级时组网服务看到版本变了会自己重开主界面（R-028，src/svc/node/reopen.go），安装向导最后一页的「打开软件」又开一个；
// 后台模式通知上点“去更新”（AgentModel::openSettings）主窗口已开着时也会多开。后开的那个把要去的页面转给已开的、叫它到前面，自己退出。
// 占位置用用户临时目录里的锁文件（同 meridiandeskui.cpp 后台模式的做法：进程退出、崩溃后自动失效），
// 后来者用本机套接字（Win 命名管道）把要去的页面发给先开的那个。管道名是全机共享的，按临时目录（每个用户不同）取摘要，
// 快速切换用户时两个用户的主窗口互不干扰。放弃“后来者找到窗口句柄直接 SetForegroundWindow”：切不了页面，Mac 上也没有。
#include "meridiandeskui.h"

#include <QCoreApplication>
#include <QCryptographicHash>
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

  void ensureAgentRunning() {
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
              QCoreApplication::quit();  // 正在控制别人时串流也随进程结束（托盘菜单的确认框写明会断开）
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
