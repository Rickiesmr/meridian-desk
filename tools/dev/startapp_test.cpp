// 开流该“新开”还是“接着用”（bugfix.md 2026-12-27，moonlight 补丁 stale-game）：真的 NvHTTP 对着一个照推流进程规矩答的 HTTPS 服务。
// 规矩同 upstream/sunshine/src/nvhttp.cpp：已经开着时 /launch 回 400，没开着时 /resume 回 503。
// 由 startapp_test.py 编译，和已经编好的主界面目标文件链接。只连本机、不碰用户的设置。
#define SDL_MAIN_HANDLED
#include <iostream>

#include <QAtomicInt>
#include <QCoreApplication>
#include <QElapsedTimer>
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

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  int failures = 0;

  void check(bool ok, const char *what, int line) {
    std::cout << (ok ? "ok   " : "FAIL ") << line << " " << what << std::endl;
    failures += ok ? 0 : 1;
  }
#define CHECK(x) check((x), #x, __LINE__)

  /// 假的推流进程
  class Host: public QSslServer {
  public:
    int game = 0;  ///< 正开着哪个，0 = 没开
    bool stuck = false;  ///< 卡住了：收下请求，一直不答
    bool broken = false;  ///< 打不开编码器：开流一律 503
    QStringList asked;  ///< 收到的请求（只记动作）
    QString last;  ///< 最后一次开流请求的整行

    Host() {
      QSslConfiguration c = QSslConfiguration::defaultConfiguration();
      c.setLocalCertificate(QSslCertificate(IdentityManager::get()->getCertificate(), QSsl::Pem));
      c.setPrivateKey(QSslKey(IdentityManager::get()->getPrivateKey(), QSsl::Rsa));
      c.setPeerVerifyMode(QSslSocket::VerifyNone);
      setSslConfiguration(c);
      connect(this, &QTcpServer::pendingConnectionAvailable, this, [this] {
        QTcpSocket *s = nextPendingConnection();
        connect(s, &QTcpSocket::readyRead, s, [this, s] {
          const QByteArray line = s->readLine();
          s->readAll();
          if (stuck) {
            return;
          }
          const QByteArray body = answer(QString::fromUtf8(line));
          s->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
          s->disconnectFromHost();
        });
      });
      listen(QHostAddress::LocalHost);
    }

    void reset(int now) {
      game = now;
      broken = false;
      asked.clear();
    }

  private:
    static QByteArray refuse(int code, const char *why) {
      return "<root status_code=\"" + QByteArray::number(code) + "\" status_message=\"" + why + "\"></root>";
    }

    QByteArray answer(const QString &line) {
      const QString verb = line.section('/', 1).section('?', 0, 0);
      asked << verb;
      if (verb == "serverinfo") {
        return "<root status_code=\"200\"><currentgame>" + QByteArray::number(game) + "</currentgame><state>SUNSHINE_SERVER_" +
               (game ? "BUSY" : "FREE") + "</state></root>";
      }
      last = line;
      if (verb == "launch" && game) {
        return refuse(400, "An app is already running on this host");
      }
      if (verb == "resume" && !game) {
        return refuse(503, "No running app to resume");
      }
      if (broken) {
        return refuse(503, "Failed to initialize video capture/encoding. Is a display connected and turned on?");
      }
      game = 7;
      return "<root status_code=\"200\"><sessionUrl0>rtspenc://ok</sessionUrl0></root>";
    }
  };

  /// 按记着的 game 开一次流，返回对方的错误码，成了是 0
  int start(Host &host, NvComputer &pc, const std::atomic_bool *cancelled = nullptr) {
    STREAM_CONFIGURATION config {};
    QString url;
    NvHTTP http(&pc);
    http.meridiandeskCancelOn(cancelled);
    try {
      http.meridiandeskStartApp(pc.currentGameId, false, 7, &config, true, false, 0, false, url);
    } catch (const GfeHttpResponseException &e) {
      return e.getStatusCode();
    } catch (const QtNetworkReplyException &e) {
      std::cout << "     网络错误 " << e.toQString().toStdString() << std::endl;
      return -1;
    }
    return url == "rtspenc://ok" ? 0 : -2;
  }
}  // namespace

int main(int argc, char **argv) {
  QCoreApplication app(argc, argv);
  QTemporaryDir tmp;
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
  QCoreApplication::setOrganizationName("test");
  QCoreApplication::setApplicationName("test");

  Host host;
  NvHTTP http(NvAddress(QStringLiteral("127.0.0.1"), 1), host.serverPort(), QSslCertificate(IdentityManager::get()->getCertificate(), QSsl::Pem), true);
  NvComputer pc(http, QStringLiteral("<root status_code=\"200\"><HttpsPort>%1</HttpsPort></root>").arg(host.serverPort()));
  pc.activeAddress = NvAddress(QStringLiteral("127.0.0.1"), 1);
  pc.activeHttpsPort = host.serverPort();
  pc.serverCert = QSslCertificate(IdentityManager::get()->getCertificate(), QSsl::Pem);
  pc.currentGameId = 0;

  // 用户 2026-12-27 碰到的：对方重启后第一次连，再调画质（同一个 NvComputer 重开一次）
  host.reset(0);
  CHECK(start(host, pc) == 0 && host.asked == QStringList({"launch"}));
  host.asked.clear();
  CHECK(start(host, pc) == 0 && host.asked == QStringList({"resume"}));

  // 记着没开，其实开着（两边记的对不上）：重新问一次再接着用；放行码第一次已经用掉，不再带
  host.reset(7);
  pc.currentGameId = 0;
  pc.meridiandeskGrant = "once";
  CHECK(start(host, pc) == 0 && host.asked == QStringList({"launch", "serverinfo", "resume"}));
  CHECK(!host.last.contains("meridiandesk_grant"));

  // 记着开着，对方的推流进程重启过：改成新开，放行码还没用掉，要带
  host.reset(0);
  pc.currentGameId = 7;
  CHECK(start(host, pc) == 0 && host.asked == QStringList({"resume", "serverinfo", "launch"}));
  CHECK(host.last.contains("meridiandesk_grant=once"));

  // 真的开不了：原样报错，不反复试
  host.reset(7);
  host.broken = true;
  pc.currentGameId = 7;
  CHECK(start(host, pc) == 503 && host.asked == QStringList({"resume", "serverinfo"}));

  // 对方卡住：launch 本来要等满 120 秒，用户点了取消马上就停（用户 2026-12-29，补丁 cancel-start）
  host.reset(0);
  host.stuck = true;
  pc.currentGameId = 0;
  std::atomic_bool cancelled = false;
  QTimer::singleShot(1000, &app, [&] { cancelled = true; });
  QElapsedTimer t;
  t.start();
  CHECK(start(host, pc, &cancelled) == -1 && t.elapsed() < 3000 && pc.currentGameId == 0);

  std::cout << (failures ? "FAILED " : "PASS ") << failures << std::endl;
  return failures ? 1 : 0;
}
