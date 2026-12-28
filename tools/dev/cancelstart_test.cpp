// 画面出来前点「取消连接」（bugfix.md 2026-12-29，moonlight 补丁 cancel-start）：真的 moonlight Session 对着本机一个会卡住的推流服务。
// 查三件事：很快停下来、不报错、停下后能接着再开一次。由 cancelstart_test.py 编译，和已经编好的主界面目标文件链接。
// 不出现窗口（offscreen；画面出不来，SDL 的串流窗口也就不会建）。只连本机、不碰用户的设置。
#define SDL_MAIN_HANDLED
#include <iostream>

#include <QAtomicInt>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QSettings>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QSslSocket>
#include <QTemporaryDir>
#include <QTimer>

#include "backend/identitymanager.h"
#include "backend/nvcomputer.h"
#include "backend/nvhttp.h"
#include "streaming/session.h"

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  int failures = 0;

  void check(bool ok, const char *what, int line) {
    std::cout << (ok ? "ok   " : "FAIL ") << line << " " << what << std::endl;
    failures += ok ? 0 : 1;
  }
#define CHECK(x) check((x), #x, __LINE__)

  /// 会卡住的推流进程：rtsp 为空时卡在开流请求上，不为空时答应开流、之后卡在 RTSP 握手上
  class Host: public QSslServer {
  public:
    QByteArray rtsp;
    int asked = 0;
    std::function<void()> onAsked = [] {};  ///< 答开流请求之前做什么

    Host() {
      QSslConfiguration c = QSslConfiguration::defaultConfiguration();
      c.setLocalCertificate(QSslCertificate(IdentityManager::get()->getCertificate(), QSsl::Pem));
      c.setPrivateKey(QSslKey(IdentityManager::get()->getPrivateKey(), QSsl::Rsa));
      c.setPeerVerifyMode(QSslSocket::VerifyNone);
      setSslConfiguration(c);
      connect(this, &QTcpServer::pendingConnectionAvailable, this, [this] {
        QTcpSocket *s = nextPendingConnection();
        connect(s, &QTcpSocket::readyRead, s, [this, s] {
          s->readAll();
          ++asked;
          onAsked();
          if (rtsp.isEmpty()) {
            return;
          }
          const QByteArray body = "<root status_code=\"200\"><sessionUrl0>" + rtsp + "</sessionUrl0></root>";
          s->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
          s->disconnectFromHost();
        });
      });
      listen(QHostAddress::LocalHost);
    }
  };

  /// 开一次流，到 ready 为真再过 0.3 秒取消。返回从取消到结束用了多少毫秒，-1 是没结束；errors 加上报了几次错
  qint64 cancelWhen(const std::function<bool()> &ready, NvComputer &pc, QQuickWindow &window, int &errors) {
    NvApp app;
    app.id = 7;
    app.name = "Desktop";
    auto *session = new Session(&pc, app);
    bool finished = false, gone = false;
    QObject::connect(session, &Session::sessionFinished, &window, [&] { finished = true; });
    QObject::connect(session, &Session::readyForDeletion, &window, [&] { gone = true; });
    QObject::connect(session, &Session::displayLaunchError, &window, [&](const QString &t) { ++errors; std::cout << "     " << t.toStdString() << std::endl; });
    QObject::connect(session, &Session::stageFailed, &window, [&](const QString &t) { ++errors; std::cout << "     " << t.toStdString() << std::endl; });
    if (!session->initialize(&window)) {
      std::cout << "     initialize 没成" << std::endl;
      return -1;
    }
    session->start();
    QElapsedTimer t;
    const auto pump = [&](const std::function<bool()> &until, int ms) {
      t.start();
      while (!until() && t.elapsed() < ms) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
      }
      return until();
    };
    if (!pump(ready, 8000)) {
      std::cout << "     没走到要卡住的那一步" << std::endl;
      return -1;
    }
    pump([] { return false; }, 300);
    if (finished) {
      std::cout << "     还没取消就结束了" << std::endl;
      return -1;
    }
    session->interrupt();
    if (!pump([&] { return finished; }, 15000)) {
      return -1;
    }
    const qint64 took = t.elapsed();
    pump([&] { return gone; }, 5000);
    session->deleteLater();
    QCoreApplication::processEvents();
    return took;
  }
}  // namespace

int main(int argc, char **argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  SDL_SetMainReady();
  QTemporaryDir tmp;
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
  QCoreApplication::setOrganizationName("test");
  QCoreApplication::setApplicationName("test");
  QGuiApplication app(argc, argv);
  QQuickWindow window;

  Host host;
  const QSslCertificate cert(IdentityManager::get()->getCertificate(), QSsl::Pem);
  NvHTTP http(NvAddress(QStringLiteral("127.0.0.1"), 1), host.serverPort(), cert, true);
  NvComputer pc(http, QStringLiteral("<root status_code=\"200\"><HttpsPort>%1</HttpsPort><appversion>7.1.431.-1</appversion>"
                                     "<ServerCodecModeSupport>1</ServerCodecModeSupport></root>").arg(host.serverPort()));
  pc.activeAddress = NvAddress(QStringLiteral("127.0.0.1"), 1);
  pc.activeHttpsPort = host.serverPort();
  pc.serverCert = cert;
  pc.currentGameId = 0;
  int errors = 0;

  std::cout << "== 卡在开流请求上（本来要等 120 秒）" << std::endl;
  qint64 took = cancelWhen([&] { return host.asked == 1; }, pc, window, errors);
  std::cout << "     " << took << " 毫秒" << std::endl;
  CHECK(took >= 0 && took < 2000 && errors == 0);

  std::cout << "== 接着再连，卡在 RTSP 握手上：上一次的取消不影响这一次，也停得下来" << std::endl;
  QTcpServer silent;  // 收下连接，一直不答
  silent.listen(QHostAddress::LocalHost);
  host.rtsp = "rtsp://127.0.0.1:" + QByteArray::number(silent.serverPort());
  took = cancelWhen([&] { return silent.hasPendingConnections(); }, pc, window, errors);
  std::cout << "     " << took << " 毫秒" << std::endl;
  CHECK(took >= 0 && took < 2000 && errors == 0);

  std::cout << "== 端口连不上（防火墙把包丢了）时也停得下来" << std::endl;
  host.asked = 0;
  host.onAsked = [&] { pc.activeAddress = NvAddress(QStringLiteral("192.0.2.1"), 1); };  // RTSP 连的是它；文档专用地址，不会有人答
  took = cancelWhen([&] { return host.asked == 1; }, pc, window, errors);
  std::cout << "     " << took << " 毫秒" << std::endl;
  CHECK(took >= 0 && took < 3000 && errors == 0);

  std::cout << (failures ? "FAILED " : "PASS ") << failures << std::endl;
  std::cout.flush();
  std::_Exit(failures ? 1 : 0);  // moonlight 的全局对象按它自己的 main 收尾，这里不替它收
}
