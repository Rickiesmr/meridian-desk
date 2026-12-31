// sessionhub.h 的实现。切换的先后见 specs/006 design.md「切换的先后」：先让新的露出来，再藏旧的，中间不露出桌面。
#include "sessionhub.h"

#include <algorithm>
#include <QCoreApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QJsonArray>
#include <QLocalSocket>
#include <QProcess>
#include <QUuid>

#include "tabchannel.h"
#include "windowframe.h"

namespace meridiandesk::app {

  namespace {
    constexpr int kMaxTabs = 6;  // R-601
    constexpr int kLateMs = 800;  // 新的那台没回话最多等多久
    constexpr int kStartMs = 20000;  // 画面进程起来连上套接字最多等多久（刚开机、杀毒软件在扫时很慢）

    QString text(const char *s) {
      return QCoreApplication::translate("session", s);
    }
  }  // namespace

  SessionHub::SessionHub(QObject *parent):
      QObject(parent) {
    m_late.setSingleShot(true);
    m_late.setInterval(kLateMs);
    connect(&m_late, &QTimer::timeout, this, [this] {
      qWarning() << "meridiandesk: 换标签时新的那台没回话，不等了";
      settle();
    });
    connect(&m_server, &QLocalServer::newConnection, this, [this] {
      while (QLocalSocket *socket = m_server.nextPendingConnection()) {
        adopt(socket);
      }
    });
    // 设备列表藏着的时候，Qt 会把关掉别的小窗当成“最后一个窗口关了”而退出
    connect(this, &SessionHub::changed, this, [this] {
      if (!m_tabs.empty()) {
        QGuiApplication::setQuitOnLastWindowClosed(false);
      } else if (!m_quitWhenDone) {
        QTimer::singleShot(500, this, [this] {
          if (m_tabs.empty()) {
            QGuiApplication::setQuitOnLastWindowClosed(true);
          }
        });
      }
    });
#ifdef Q_OS_MACOS
    // 画面进程不进程坞、也不在 Command+Tab 里：用户切回来时到前台的是这个进程，设备列表藏着就把画面拿出来
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
      if (state == Qt::ApplicationActive && count() > 0 && m_mainWindow && !m_mainWindow->isVisible()) {
        showCurrent();
      }
    });
#endif
  }

  SessionHub::~SessionHub() = default;

  SessionHub::Tab *SessionHub::find(const QString &id) const {
    const auto it = std::find_if(m_tabs.begin(), m_tabs.end(), [&](const auto &t) { return t->id == id; });
    return it == m_tabs.end() || id.isEmpty() ? nullptr : it->get();
  }

  SessionHub::Tab *SessionHub::findDevice(const QString &deviceId) const {
    const auto it = std::find_if(m_tabs.begin(), m_tabs.end(), [&](const auto &t) { return t->listed && !t->closing && t->deviceId == deviceId; });
    return it == m_tabs.end() || deviceId.isEmpty() ? nullptr : it->get();
  }

  int SessionHub::count() const {
    return int(std::count_if(m_tabs.begin(), m_tabs.end(), [](const auto &t) { return t->listed && !t->closing; }));
  }

  QStringList SessionHub::controllingIds() const {
    QStringList out;
    for (const auto &t : m_tabs) {
      if (t->listed && !t->closing && !t->deviceId.isEmpty()) {
        out << t->deviceId;
      }
    }
    return out;
  }

  void SessionHub::setQuitWhenDone(bool on) {
    if (on != m_quitWhenDone) {
      m_quitWhenDone = on;
      emit changed();
    }
  }

  void SessionHub::setMainWindow(QWindow *window) {
    m_mainWindow = window;
    emit changed();
  }

  void SessionHub::connectTo(const QString &deviceId, const QString &deviceName, const QVariantMap &device) {
    if (findDevice(deviceId)) {
      showDevice(deviceId);
      return;
    }
    open({{"id", deviceId}, {"name", deviceName}, {"device", QJsonObject::fromVariantMap(device)}}, deviceId, deviceName);
  }

  void SessionHub::connectDirect(const QString &code, const QString &pin) {
    open({{"code", code}, {"pin", pin}}, {}, text("对方的电脑"));
  }

  bool SessionHub::listen() {
    if (m_server.isListening()) {
      return true;
    }
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    // 名字随机：不会和上次崩溃留下的撞上。Windows 上管道名列得出来，挡住同一用户别的程序的是标签编号（adopt），不是名字
    if (!m_server.listen(QStringLiteral("meridiandesk-tabs-") + QUuid::createUuid().toString(QUuid::Id128))) {
      qWarning() << "meridiandesk: 标签页的套接字开不了" << m_server.errorString();
      return false;
    }
    return true;
  }

  void SessionHub::open(const QJsonObject &request, const QString &deviceId, const QString &name) {
    if (!m_pending.isEmpty()) {
      return;  // 一次只等一台（R-601）
    }
    if (count() >= kMaxTabs) {
      refuse(name, text("最多同时控制 %1 台，先断开一台再连").arg(kMaxTabs), false);
      return;
    }
    auto tab = std::make_unique<Tab>();
    tab->id = QUuid::createUuid().toString(QUuid::Id128);
    tab->request = request;
    tab->deviceId = deviceId;
    QProcess process;
    process.setProgram(QCoreApplication::applicationFilePath());
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const bool listening = listen();
    env.insert(QString::fromLatin1(kSessionEnv), m_server.serverName() + '/' + tab->id);
    process.setProcessEnvironment(env);
    if (!listening || !process.startDetached(&tab->pid)) {
      qWarning() << "meridiandesk: 画面进程起不来" << process.errorString();
      refuse(name, text("画面打不开，退出 Meridian Desk 再打开试试"), false);
      return;
    }
    qInfo() << "meridiandesk: 起了画面进程" << tab->pid;
    m_pending = tab->id;
    m_pendingId = deviceId;
    m_deviceName = name;
    m_phase = SessionModel::Asking;
    m_message.clear();
    m_secondsLeft = m_queuePosition = 0;
    m_hostStarting = m_endedAfterStream = false;
    QTimer::singleShot(kStartMs, this, [this, id = tab->id] {
      if (Tab *t = find(id); t && !t->socket) {
        finish(id, text("画面打不开，退出 Meridian Desk 再打开试试"));
      }
    });
    m_tabs.push_back(std::move(tab));
    emit changed();
  }

  void SessionHub::adopt(QLocalSocket *socket) {
    connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    onMessage(socket, this, [this, socket](const QString &type, const QJsonObject &body) {
      if (type != QLatin1String("hello")) {
        onTab(socket->property("tab").toString(), type, body);
        return;
      }
      Tab *tab = find(body.value("id").toString());
      if (!tab || tab->socket) {
        socket->abort();  // 等它起来的时候用户已经取消了
        return;
      }
      tab->socket = socket;
      socket->setProperty("tab", tab->id);
      connect(socket, &QLocalSocket::disconnected, this, [this, id = tab->id] {
        finish(id, text("画面程序意外退出了"));  // 正常结束的在这之前已经去掉，不会走到这
      }, Qt::QueuedConnection);  // 发消息时才发现它没了的话，当场 finish 会在遍历 m_tabs 的半路上删东西
      sendMessage(socket, "connect", tab->request);
      tab->request = {};  // 里面可能有 PIN，用完就不留
    });
  }

  void SessionHub::onTab(const QString &id, const QString &type, const QJsonObject &body) {
    Tab *tab = find(id);
    if (!tab) {
      return;
    }
    if (type == QLatin1String("state")) {
      onState(tab, body);
      return;
    }
    if (type == QLatin1String("shown")) {
      if (id == m_front) {
        settle();
      }
      return;
    }
    if (id == m_front && m_settled && body.contains("frame")) {
      m_frame = body.value("frame").toObject();
      m_fullscreen = body.value("fullscreen").toBool();
    }
    if (type == QLatin1String("activate")) {
      if (Tab *other = find(body.value("id").toString())) {
        activate(other);
      }
    } else if (type == QLatin1String("close")) {
      if (Tab *other = find(body.value("id").toString())) {
        close(other, body.value("sure").toBool());
      }
    } else if (type == QLatin1String("closeAll")) {
      for (const auto &t : m_tabs) {
        if (t->listed) {
          t->closing = t->id != m_front;  // 藏着的先算没了，断开时不会一台一台换到前面来闪
          sendMessage(t->socket, "disconnect");
        }
      }
    } else if (type == QLatin1String("devices")) {
      emit showMain();
    }
  }

  void SessionHub::onState(Tab *tab, const QJsonObject &state) {
    const int before = tab->state.value("phase").toInt(), phase = state.value("phase").toInt();
    const QString id = tab->id, message = state.value("message").toString();
    tab->state = state;
    if (id == m_front && m_settled && !state.value("frame").toObject().isEmpty()) {
      m_frame = state.value("frame").toObject();
      m_fullscreen = state.value("fullscreen").toBool();
    }
    if (phase == SessionModel::Failed) {
      // 正看着的那台重连没成：它自己的窗口上写着原因，看完点了才算完；没在看的只提示一句
      if (tab->listed && !tab->closing && state.value("dropped").toBool() && id == m_front && m_settled) {
        broadcast();
        emit changed();
        return;
      }
      finish(id, message);
      return;
    }
    if (phase == SessionModel::Idle) {
      if (before != SessionModel::Idle) {
        finish(id, {});
      }
      return;  // 刚起来，还没开始连
    }
    if (id == m_pending) {
      m_phase = phase;
      m_deviceName = state.value("name").toString();
      m_secondsLeft = state.value("secondsLeft").toInt();
      m_queuePosition = state.value("queuePosition").toInt();
      m_hostStarting = state.value("hostStarting").toBool();
    }
    if (phase == SessionModel::Streaming && !tab->listed) {
      tab->listed = true;
      if (id == m_pending) {
        m_pending.clear();
        m_pendingId.clear();
        m_phase = SessionModel::Idle;
      }
      m_hideMain = true;
      activate(tab);
    }
    broadcast();
    emit changed();
  }

  void SessionHub::activate(Tab *tab) {
    if (!tab->listed || tab->closing) {
      return;
    }
    m_front = tab->id;
    m_settled = false;
    broadcast();
    letForward(tab->pid);
    QJsonObject show {{"frame", m_frame}, {"fullscreen", m_fullscreen}};
    if (m_mainWindow && m_mainWindow->isVisible()) {
      show.insert("stage", frameOf(nativeWindow(m_mainWindow)));
    }
    sendMessage(tab->socket, "show", show);
    m_late.start();
  }

  void SessionHub::settle() {
    m_late.stop();
    m_settled = true;
    for (const auto &t : m_tabs) {
      if (t->id == m_front) {
        if (t->ask) {
          t->ask = false;
          sendMessage(t->socket, "ask");
        }
      } else if (t->listed) {
        t->ask = false;  // 还没来得及问就换走了：不关了
        sendMessage(t->socket, "hide");  // 要关的也先藏：串流窗口关掉到进程退出之间，外层窗口会空着露一下
      }
    }
    dropClosing();
    if (m_hideMain) {
      m_hideMain = false;
      emit hideMain();
    }
  }

  void SessionHub::dropClosing() {
    for (const auto &t : m_tabs) {
      if (t->closing) {
        sendMessage(t->socket, "disconnect");
      }
    }
  }

  void SessionHub::close(Tab *tab, bool sure) {
    if (!sure && tab->state.value("transfers").toInt() > 0) {
      if (tab->id == m_front && m_settled) {
        sendMessage(tab->socket, "ask");  // 再 activate 一次会把刚弹出的那一问的激活抢走，它就自己收了
      } else {
        tab->ask = true;  // 露出来了才知道那一问该摆在哪，settle 里再问
        activate(tab);
      }
      return;
    }
    Tab *instead = tab->id == m_front ? find(tabInstead(tabs(), tab->id)) : nullptr;
    if (!instead) {
      sendMessage(tab->socket, "disconnect");
      return;
    }
    tab->closing = true;  // 相邻的先露出来，settle 里再断它
    activate(instead);
    emit changed();
  }

  void SessionHub::finish(const QString &id, const QString &reason) {
    const auto it = std::find_if(m_tabs.begin(), m_tabs.end(), [&](const auto &t) { return t->id == id; });
    if (it == m_tabs.end()) {
      return;
    }
    const QString instead = id == m_front ? tabInstead(tabs(), id) : m_front;
    const std::unique_ptr<Tab> tab = std::move(*it);
    m_tabs.erase(it);
    sendMessage(tab->socket, "quit");
    const auto leave = [] { QTimer::singleShot(0, qApp, [] { QCoreApplication::exit(0); }); };
    const QString name = tab->state.value("name").toString();
    if (id == m_pending) {
      m_pending.clear();
      if (reason.isEmpty()) {
        m_pendingId.clear();
        m_phase = SessionModel::Idle;
      } else {
        refuse(name.isEmpty() ? m_deviceName : name, reason, false);
      }
      if (m_tabs.empty() && m_quitWhenDone) {
        leave();  // 等的时候设备列表就关了，没有窗口能说原因
      }
    }
    if (tab->listed) {
      Tab *next = find(instead);
      if (next && id == m_front) {
        if (m_mainWindow && m_mainWindow->isActive()) {
          // 用户正在设备列表里点东西：别的画面不跳出来盖住它。列表关掉时（MainWindow.qml）、点「切到画面」时才露面
          m_front = next->id;
          m_settled = false;  // 它还藏着，报来的窗口位置是旧的，不算数
          m_late.stop();
          dropClosing();
        } else {
          activate(next);
        }
      }
      broadcast();
      if (next && !reason.isEmpty()) {
        sendMessage(next->socket, "notice", {{"text", text("和%1的连接已结束：%2").arg(name, reason)}});
      } else if (count() == 0) {
        m_front.clear();
        m_frame = {};
        m_fullscreen = false;
        m_settled = true;
        m_late.stop();
        dropClosing();  // 本来等接替它的露出来再断，现在接替的也没了
        if (!reason.isEmpty() && !tab->state.value("dropped").toBool() && m_pending.isEmpty()) {
          refuse(name, reason, true);
        }
        if (m_quitWhenDone && m_pending.isEmpty() && reason.isEmpty()) {
          leave();
        } else {
          emit showMain();
        }
      }
    }
    emit changed();
  }

  void SessionHub::refuse(const QString &name, const QString &reason, bool ended) {
    m_phase = SessionModel::Failed;
    m_pendingId.clear();
    m_deviceName = name;
    m_message = reason;
    m_endedAfterStream = ended;
    emit changed();
  }

  void SessionHub::cancel() {
    if (Tab *tab = find(m_pending)) {
      if (tab->socket) {
        sendMessage(tab->socket, "cancel");  // 它回到 Idle 时 finish
      } else {
        finish(tab->id, {});  // 还没起来：连上套接字时认不到标签，自己退
      }
    }
  }

  void SessionHub::dismiss() {
    if (m_phase == SessionModel::Failed) {
      m_phase = SessionModel::Idle;
      m_message.clear();
      emit changed();
    }
  }

  void SessionHub::showDevice(const QString &deviceId) {
    if (Tab *tab = findDevice(deviceId)) {
      m_hideMain = true;
      activate(tab);
    }
  }

  void SessionHub::showCurrent() {
    if (Tab *tab = find(m_front)) {
      activate(tab);
    }
  }

  void SessionHub::disconnectDevice(const QString &deviceId) {
    if (Tab *tab = findDevice(deviceId)) {
      sendMessage(tab->socket, "disconnect");
    }
  }

  void SessionHub::followLink(const QVariantMap &device) {
    const QString id = device.value("id").toString();
    for (const auto &t : m_tabs) {
      if (!id.isEmpty() && t->deviceId == id) {
        sendMessage(t->socket, "device", {{"linkKind", device.value("linkKind").toString()}, {"latencyMs", device.value("latencyMs").toInt()}});
      }
    }
  }

  QVariantList SessionHub::tabs() const {
    QVariantList out;
    for (const auto &t : m_tabs) {
      if (t->listed && !t->closing) {
        out << QVariantMap {{"id", t->id}, {"pid", t->pid}, {"name", t->state.value("name").toString()}, {"kind", t->state.value("linkKind").toString()},
                            {"reconnecting", t->state.value("reconnecting").toBool()}, {"busy", t->state.value("transfers").toInt() > 0}};
      }
    }
    return out;
  }

  void SessionHub::broadcast() {
    const QVariantList now {QVariant(tabs()), m_front};
    if (now == m_sent) {
      return;
    }
    m_sent = now;
    const QJsonObject body {{"tabs", QJsonArray::fromVariantList(tabs())}, {"front", m_front}, {"hub", QCoreApplication::applicationPid()}};
    for (const auto &t : m_tabs) {
      sendMessage(t->socket, "tabs", body);
    }
  }

}  // namespace meridiandesk::app
