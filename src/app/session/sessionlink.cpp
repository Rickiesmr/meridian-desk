// sessionlink.h 的实现。
#include "sessionlink.h"

#include <cstdlib>
#include <QCoreApplication>
#include <QDebug>
#include <QJsonArray>
#include <QLocalSocket>

#include "sessionmodel.h"
#include "tabchannel.h"
#include "windowframe.h"

namespace meridiandesk::app {

  namespace {
    /// 读一次就从环境里拿掉：本进程再起别的程序时不带过去
    const QString &sessionEnv() {
      static const QString value = [] {
        const QString v = qEnvironmentVariable(kSessionEnv);
        qunsetenv(kSessionEnv);
        return v;
      }();
      return value;
    }
  }  // namespace

  bool SessionLink::isSessionProcess() { return !sessionEnv().isEmpty(); }

  SessionLink::SessionLink(SessionModel *session, QObject *parent):
      QObject(parent),
      m_session(session),
      m_socket(new QLocalSocket(this)),
      m_id(sessionEnv().section('/', -1)) {
    Session::s_MeridianDeskPlace = [this](void *window) {
      m_streamWindow = window;
      return applyFrame(window, m_frame);
    };
    Session::s_MeridianDeskShown = [this] { QTimer::singleShot(0, this, [this] {
#ifdef Q_OS_MACOS
      comeForward();
#endif
      windowMoved();
      sendMessage(m_socket, "shown");
    }); };
    // 在 moonlight 的按键处理里调：切换会马上藏掉它的窗口，等它处理完这一下再说
    Session::s_MeridianDeskStep = [this](int by) { QTimer::singleShot(0, this, [this, by] { step(by); }); };
#ifdef Q_OS_MACOS
    Session::s_MeridianDeskMayHide = [this] { return !inFullscreenSpace(m_streamWindow); };
#endif
    connect(session, &SessionModel::changed, this, &SessionLink::report);
    connect(session, &SessionModel::linkChanged, this, &SessionLink::report);
    connect(session->transfer()->queue(), &TransferQueue::changed, this, &SessionLink::report);
    onMessage(m_socket, this, [this](const QString &type, const QJsonObject &body) { onHub(type, body); });
    connect(m_socket, &QLocalSocket::disconnected, this, &SessionLink::leave);
    connect(m_socket, &QLocalSocket::errorOccurred, this, [this] {
      if (m_socket->state() != QLocalSocket::ConnectedState) {
        leave();
      }
    });
    connect(m_socket, &QLocalSocket::connected, this, [this] { sendMessage(m_socket, "hello", {{"id", m_id}}); });
    m_session->setBackground(true, false);  // 主程序叫出来才出来
    m_socket->connectToServer(sessionEnv().section('/', 0, -2));
  }

  void SessionLink::onHub(const QString &type, const QJsonObject &body) {
    if (type == QLatin1String("connect")) {
      if (body.contains("code")) {
        m_session->connectDirect(body.value("code").toString(), body.value("pin").toString());
      } else {
        m_session->connectTo(body.value("id").toString(), body.value("name").toString(), body.value("device").toObject().toVariantMap());
      }
    } else if (type == QLatin1String("device")) {
      m_session->followLink(body.toVariantMap());
    } else if (type == QLatin1String("tabs")) {
      m_tabs = body.value("tabs").toArray().toVariantList();
      m_hubPid = body.value("hub").toInteger();
      emit tabsChanged();
    } else if (type == QLatin1String("show")) {
      show(body);
    } else if (type == QLatin1String("hide")) {
      hide();
    } else if (type == QLatin1String("cancel")) {
      m_session->cancel();
    } else if (type == QLatin1String("disconnect")) {
      m_session->phase() == SessionModel::Streaming ? m_session->disconnect() : m_session->phase() == SessionModel::Failed ? m_session->dismiss() : m_session->cancel();
    } else if (type == QLatin1String("notice")) {
      emit notice(body.value("text").toString());
    } else if (type == QLatin1String("ask")) {
      emit askStop();
    } else if (type == QLatin1String("quit")) {
      leave();
    }
  }

  void SessionLink::show(const QJsonObject &body) {
    if (const QJsonObject frame = body.value("frame").toObject(); !frame.isEmpty()) {
      m_frame = frame;
    }
    if (!m_front) {
      const QJsonObject at = m_frame.isEmpty() ? body.value("stage").toObject() : m_frame;
      if (m_stage) {
        applyFrame(m_stageWindow, at);
      }
      applyFrame(m_standIn, m_frame);
    }
    qInfo() << "meridiandesk: 这台换到前面" << m_session->deviceName();
    m_front = true;
    const bool streaming = m_session->setBackground(false, body.value("fullscreen").toBool());
    emit frontChanged();
    if (streaming) {
      return;  // 串流窗口在它自己的事件循环里露出来，那时回 shown
    }
    if (QWindow *w = m_stage ? m_stageWindow : m_standIn; w && w->isVisible()) {
      if (w->windowStates() & Qt::WindowMinimized) {
        w->setWindowStates(w->windowStates() & ~Qt::WindowMinimized);
      }
      w->raise();
      w->requestActivate();
#ifdef Q_OS_MACOS
      comeForward();
#endif
    }
    // 等界面把第一帧画上去再说露出来了，不然旧的先藏，会闪一下空白
    QTimer::singleShot(50, this, [this] { sendMessage(m_socket, "shown"); });
  }

  void SessionLink::hide() {
    if (m_front) {
      qInfo() << "meridiandesk: 这台换到后面" << m_session->deviceName();
      m_front = false;
      m_session->setBackground(true, false);
      emit frontChanged();
    }
  }

  void SessionLink::setStage(bool on) {
    if (on == m_stage) {
      return;
    }
    if (on && m_front) {
      applyFrame(m_stageWindow, m_frame);  // 重连、调画质时串流窗口关了，等待页出在同一个地方
    }
    m_stage = on;
    emit frontChanged();
  }

  void SessionLink::activate(const QString &id) {
    if (id == m_id || id.isEmpty()) {
      return;
    }
    for (const QVariant &t : m_tabs) {
      if (t.toMap().value("id").toString() == id) {
        letForward(t.toMap().value("pid").toLongLong());
        tell("activate", {{"id", id}});
        return;
      }
    }
  }

  void SessionLink::step(int by) { activate(tabAfter(m_tabs, m_id, by)); }

  void SessionLink::close(const QString &id, bool sure) {
    const QString instead = tabInstead(m_tabs, m_id);
    if (id == m_id) {
      for (const QVariant &t : m_tabs) {
        if (t.toMap().value("id").toString() == instead) {
          letForward(t.toMap().value("pid").toLongLong());
        }
      }
    }
    tell("close", {{"id", id}, {"sure", sure}});
  }

  void SessionLink::closeAll() {
    letForward(m_hubPid);
    tell("closeAll");
  }

  void SessionLink::openDevices() {
    letForward(m_hubPid);
    tell("devices");
  }

  void *SessionLink::visibleWindow() const {
    if (m_stage) {
      return m_stageWindow && m_stageWindow->isVisible() ? nativeWindow(m_stageWindow) : nullptr;
    }
    return m_standIn ? nativeWindow(m_standIn) : m_streamWindow;
  }

  void SessionLink::tell(const char *type, QJsonObject body) {
    // 全屏时不现量：量到的是整块屏幕，换过去的那台退出全屏就缩不回来了
    const bool fullscreen = !m_stage && !m_session->windowed();
    if (const QJsonObject frame = fullscreen ? m_frame : frameOf(visibleWindow()); !frame.isEmpty()) {
      body.insert("frame", frame);
      body.insert("fullscreen", fullscreen);
    }
    sendMessage(m_socket, type, body);
  }

  void SessionLink::windowMoved() {
    if (m_front && !m_stage && m_session->windowed()) {
      if (const QJsonObject frame = frameOf(visibleWindow()); !frame.isEmpty()) {
        m_frame = frame;
      }
    }
    report();
  }

  void SessionLink::report() {
    QJsonObject now {
      {"phase", m_session->phase()}, {"message", m_session->message()}, {"name", m_session->deviceName()},
      {"secondsLeft", m_session->secondsLeft()}, {"queuePosition", m_session->queuePosition()},
      {"hostStarting", m_session->hostStarting()}, {"dropped", m_session->dropped()}, {"linkKind", m_session->linkKind()},
      {"reconnecting", m_session->reconnecting()}, {"transfers", m_session->transfer()->queue()->unfinished()},
      {"fullscreen", !m_stage && !m_session->windowed()}, {"frame", m_frame},
    };
    if (now == m_sent) {
      return;
    }
    m_sent = now;
    if (m_session->phase() == SessionModel::Idle || m_session->phase() == SessionModel::Failed) {
      letForward(m_hubPid);
      letForward(0);  // 这台没了，接着露出来的是谁还不知道：Win 上谁都行（只认最后说的），Mac 上只能指名主程序
    }
    sendMessage(m_socket, "state", now);
  }

  void SessionLink::leave() {
    if (m_leaving) {
      return;
    }
    m_leaving = true;
    hide();
    // 组网服务把“断开”“撤回”转到对方要一两个来回，进程先没了转发就中止，对方的提示条、允许弹窗会一直挂着（peer.go：
    // 流断了不算结束）。窗口已经藏了、标签也没了，多留几秒用户看不到；对方连不上时到点照样走
    const auto done = [this] {
      const bool over = m_session->phase() == SessionModel::Idle || m_session->phase() == SessionModel::Failed;
      if (over && !m_session->farewellPending()) {
        QCoreApplication::exit(0);
      }
    };
    connect(m_session, &SessionModel::changed, this, done, Qt::QueuedConnection);
    connect(m_session, &SessionModel::farewellsDone, this, done, Qt::QueuedConnection);
    if (m_session->phase() == SessionModel::Streaming) {
      m_session->disconnect();
    } else if (m_session->phase() != SessionModel::Idle && m_session->phase() != SessionModel::Failed) {
      m_session->cancel();
    }
    QTimer::singleShot(0, this, done);
    QTimer::singleShot(15000, this, [] {
      qWarning() << "meridiandesk: 画面进程收尾卡住了，直接退出";
      std::_Exit(0);
    });
  }

}  // namespace meridiandesk::app
