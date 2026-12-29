// 对方的推流服务还没起来时先等着（bugfix.md 2026-12-28，src/app/session/hostinfo.h）：真的 NvHTTP 和 SessionModel，对着本机一个晚开的端口。
// 由 hostinfo_test.py 编译，和已经编好的主界面目标文件链接。不开窗口、只连本机、不碰用户的设置。
#define SDL_MAIN_HANDLED  // sessionmodel.h 带进来的 SDL.h 会把 main 改名成 SDL_main
#include <iostream>

#include <QAbstractGrpcChannel>
#include <QAtomicInt>
#include <QElapsedTimer>
#include <QGrpcOperationContext>
#include <QGuiApplication>
#include <QPointer>
#include <QProtobufSerializer>
#include <QSettings>
#include <QSslCertificate>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QTimer>

#include "backend/identitymanager.h"
#include "backend/nvhttp.h"
#include "session/hostinfo.h"
#include "session/sessionmodel.h"

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  int failures = 0;

  void check(bool ok, const char *what, int line) {
    std::cout << (ok ? "ok   " : "FAIL ") << line << " " << what << std::endl;
    failures += ok ? 0 : 1;
  }
#define CHECK(x) check((x), #x, __LINE__)

  /// 假的推流进程：前 silent 个连接收下但不答（像防火墙把包丢了），之后照常答
  class Host: public QTcpServer {
  public:
    int silent = 0;
    int seen = 0;
    Host() {
      connect(this, &QTcpServer::pendingConnectionAvailable, this, [this] {
        QTcpSocket *s = nextPendingConnection();
        if (seen++ < silent) {
          return;
        }
        connect(s, &QTcpSocket::readyRead, s, [s] {
          s->readAll();
          const QByteArray body = "<root status_code=\"200\"><HttpsPort>1</HttpsPort></root>";
          s->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
          s->disconnectFromHost();
        });
      });
    }
  };

  quint16 freePort() {
    QTcpServer s;
    s.listen(QHostAddress::LocalHost);
    return s.serverPort();
  }

  /// 等一次：返回读到的内容，连不上返回空
  QString ask(quint16 port, int limitMs, int &waits, bool stopOnWait = false) {
    NvHTTP http(NvAddress(QStringLiteral("127.0.0.1"), port), 0, QSslCertificate(), true);
    std::atomic_bool stop = false;
    waits = 0;
    try {
      return waitServerInfo(http, stop, [&] { ++waits; stop = stopOnWait; }, limitMs);
    } catch (const QtNetworkReplyException &) {
      return {};
    }
  }

  /// 假的组网服务：只记一元调用的方法名，Connect 流的更新由测试推
  class FakeService: public QAbstractGrpcChannel {
  public:
    std::shared_ptr<QAbstractProtobufSerializer> serializer() const override { return m_serializer; }
    QStringList calls;
    QPointer<QGrpcOperationContext> stream;
    void push(const pb::ConnectUpdate &u) {
      emit stream->messageReceived(m_serializer->serialize(&u));
      QCoreApplication::processEvents();
    }

  private:
    void call(QGrpcOperationContext *ctx, QByteArray &&) override { calls << QString(ctx->method()); }
    void serverStream(QGrpcOperationContext *ctx, QByteArray &&) override { stream = ctx; }
    void clientStream(QGrpcOperationContext *, QByteArray &&) override {}
    void bidiStream(QGrpcOperationContext *, QByteArray &&) override {}
    std::shared_ptr<QProtobufSerializer> m_serializer = std::make_shared<QProtobufSerializer>();
  };

  bool waitFor(const std::function<bool()> &cond, int ms) {
    QElapsedTimer t;
    t.start();
    while (!cond() && t.elapsed() < ms) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    }
    return cond();
  }
}  // namespace

int main(int argc, char **argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QTemporaryDir settings;
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
  QCoreApplication::setOrganizationName("meridiandesk-test");
  QCoreApplication::setApplicationName("hostinfo_test");
  QGuiApplication app(argc, argv);
  int waits = 0;

  std::cout << "== 已经起来了：一次就读到，不提示在等" << std::endl;
  Host ready;
  ready.listen(QHostAddress::LocalHost);
  CHECK(ask(ready.serverPort(), 10000, waits).contains("HttpsPort") && waits == 0 && ready.seen == 1);

  std::cout << "== 用户碰到的：第一次没回应，等满 5 秒；接着再试就通了，只提示一次" << std::endl;
  Host slow;
  slow.silent = 1;
  slow.listen(QHostAddress::LocalHost);
  CHECK(ask(slow.serverPort(), 20000, waits).contains("HttpsPort") && waits == 1 && slow.seen == 2);

  std::cout << "== 端口 7 秒后才开（超过一次请求的 5 秒）" << std::endl;
  Host late;
  const quint16 port = freePort();
  QTimer::singleShot(7000, &late, [&] { late.listen(QHostAddress::LocalHost, port); });
  CHECK(ask(port, 20000, waits).contains("HttpsPort") && waits == 1);

  std::cout << "== 一直没起来：到上限就报错；中途不要了就不再试" << std::endl;
  QElapsedTimer t;
  t.start();
  CHECK(ask(freePort(), 5000, waits).isEmpty() && waits == 1 && t.elapsed() < 11000);
  t.restart();
  CHECK(ask(freePort(), 60000, waits, true).isEmpty() && t.elapsed() < 11000);

  std::cout << "== 真的走一遍连接：放行后对方没起来，界面说在等；取消就回到没有连接，不报失败" << std::endl;
  auto service = std::make_shared<FakeService>();
  ipc().attachChannel(service);
  SessionModel m;
  m.connectTo("d1", "PC", {});
  pb::Grant g;
  g.setStreamEndpoint(QStringLiteral("127.0.0.1:%1").arg(freePort()));
  g.setStreamServerCertPem(QString::fromUtf8(IdentityManager::get()->getCertificate()));
  pb::ConnectUpdate u;
  u.setRequestId("r1");
  u.setGrant(g);
  service->push(u);
  CHECK(m.phase() == SessionModel::Preparing && !m.hostStarting());
  CHECK(waitFor([&] { return m.hostStarting(); }, 8000) && m.phase() == SessionModel::Preparing);
  m.cancel();
  CHECK(m.phase() == SessionModel::Idle && !m.hostStarting() && service->calls.contains("Disconnect"));
  t.restart();
  CHECK(QThreadPool::globalInstance()->waitForDone(8000));
  QCoreApplication::processEvents();
  CHECK(m.phase() == SessionModel::Idle && m.message().isEmpty());

  std::cout << "== 对方卡住没回音时取消：界面马上回到没有连接；请求编号后来才到，到了就撤回；撞上放行就结束会话" << std::endl;
  const auto update = [](const char *id, bool grant) {
    pb::ConnectUpdate w;
    w.setRequestId(QString::fromUtf8(id));
    if (grant) {
      w.setGrant(pb::Grant());
    } else {
      w.setWaitingSecondsLeft(30);
    }
    return w;
  };
  service->calls.clear();
  m.connectTo("d1", "PC", {});
  CHECK(m.phase() == SessionModel::Asking);
  m.cancel();
  CHECK(m.phase() == SessionModel::Idle && service->calls.isEmpty());
  service->push(update("r2", false));
  CHECK(service->calls == QStringList({"Cancel"}) && m.phase() == SessionModel::Idle);
  service->push(update("r2", false));
  CHECK(service->calls == QStringList({"Cancel"}));
  service->push(update("r2", true));
  CHECK(service->calls == QStringList({"Cancel", "Disconnect"}) && m.phase() == SessionModel::Idle);

  std::cout << "== 等对方点允许时取消，马上再连一次：上一次的迟到消息不影响这一次" << std::endl;
  service->calls.clear();
  m.connectTo("d1", "PC", {});
  service->push(update("r3", false));
  CHECK(m.phase() == SessionModel::Waiting);
  m.cancel();
  CHECK(m.phase() == SessionModel::Idle && service->calls == QStringList({"Cancel"}));
  const QPointer<QGrpcOperationContext> old = service->stream;
  m.connectTo("d1", "PC", {});
  const QPointer<QGrpcOperationContext> now = service->stream;
  CHECK(old && now && old != now);
  service->stream = old;
  service->push(update("r3", true));
  CHECK(m.phase() == SessionModel::Asking && service->calls == QStringList({"Cancel", "Disconnect"}));
  service->stream = now;
  m.cancel();

  std::cout << "== 连上时走中继、后来直连了：标题栏上的连接方式跟着变（以前只在点连接时取一次）" << std::endl;
  m.connectTo("d1", "PC", {{"linkKind", "linking"}, {"latencyMs", 90}});
  CHECK(m.linkKind() == "linking" && m.deviceId() == "d1");
  int told = 0;
  QObject::connect(&m, &SessionModel::linkChanged, &m, [&] { ++told; });
  m.followLink({{"linkKind", "direct"}, {"latencyMs", 7}});
  CHECK(m.linkKind() == "direct" && m.latencyMs() == 7 && told == 1);
  m.followLink({{"linkKind", "direct"}, {"latencyMs", 7}});
  m.followLink({{"linkKind", "none"}});  // 对方的服务正在重启：画面还在，不闪没
  m.followLink({});
  CHECK(m.linkKind() == "direct" && told == 1);
  m.cancel();

  std::cout << (failures ? "FAILED " : "PASS ") << failures << std::endl;
  return failures ? 1 : 0;
}
