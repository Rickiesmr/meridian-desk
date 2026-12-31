// 串流窗口换到后面、回到前面（specs/006 R-602、R-604，moonlight 补丁 stream-tabs）：真的 moonlight Session 和 SDL 窗口，
// 对着本机一个把握手走完、不发画面的假推流服务。由 streamtabs_test.py 编译，在看不见的桌面上跑，屏幕上不出现任何东西。
// 查：在后台开流时窗口一直不露出来；叫出来时摆在给的位置；藏起来、最大化、全屏来回都对；藏着也能断开。
#define SDL_MAIN_HANDLED
#include <atomic>
#include <fstream>
#include <thread>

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
#include <QUdpSocket>

#include "backend/identitymanager.h"
#include "backend/nvcomputer.h"
#include "backend/nvhttp.h"
#include "session/windowframe.h"
#include "settings/streamingpreferences.h"
#include "streaming/session.h"
#include <enet/enet.h>

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  std::ofstream out;
  int failures = 0;

  void check(bool ok, const char *what) {
    out << (ok ? "ok   " : "FAIL ") << what << std::endl;
    failures += ok ? 0 : 1;
  }

  /// 假推流服务：答应开流，把 RTSP 走完，收下控制通道。RTSP 和 HTTPS 在主线程（开流前主线程在转），控制通道和视频口自己一个线程
  class Host: public QSslServer {
  public:
    QTcpServer rtsp;
    std::atomic_bool stop {false};
    std::atomic_int control {0};
    std::thread media;
    std::atomic_int controlPort {0}, videoPort {0};

    Host() {
      QSslConfiguration c = QSslConfiguration::defaultConfiguration();
      c.setLocalCertificate(QSslCertificate(IdentityManager::get()->getCertificate(), QSsl::Pem));
      c.setPrivateKey(QSslKey(IdentityManager::get()->getPrivateKey(), QSsl::Rsa));
      c.setPeerVerifyMode(QSslSocket::VerifyNone);
      setSslConfiguration(c);
      rtsp.listen(QHostAddress::LocalHost);
      connect(this, &QTcpServer::pendingConnectionAvailable, this, [this] {
        QTcpSocket *s = nextPendingConnection();
        connect(s, &QTcpSocket::readyRead, s, [this, s] {
          s->readAll();
          const QByteArray body = "<root status_code=\"200\"><gamesession>1</gamesession><sessionUrl0>rtsp://127.0.0.1:" + QByteArray::number(rtsp.serverPort()) + "</sessionUrl0></root>";
          s->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
          s->disconnectFromHost();
        });
      });
      connect(&rtsp, &QTcpServer::newConnection, this, [this] {
        QTcpSocket *s = rtsp.nextPendingConnection();
        connect(s, &QTcpSocket::readyRead, s, [this, s] { answer(s); });
      });
      listen(QHostAddress::LocalHost);
      media = std::thread([this] { serveMedia(); });
      while (!controlPort || !videoPort) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
    }
    ~Host() override {
      stop = true;
      media.join();
    }

  private:
    void answer(QTcpSocket *s) {
      const QByteArray ask = s->peek(65536);
      const int head = ask.indexOf("\r\n\r\n");
      if (head < 0) {
        return;
      }
      const auto field = [&](const QByteArray &name) {
        const int i = ask.toLower().indexOf(name.toLower() + ":");
        return i < 0 ? QByteArray("0") : ask.mid(i + name.size() + 1, ask.indexOf("\r\n", i) - i - name.size() - 1).trimmed();
      };
      if (ask.size() < head + 4 + field("Content-length").toInt()) {
        return;  // ANNOUNCE 的正文还没到齐
      }
      s->readAll();
      const int port = ask.contains("control") ? controlPort : videoPort;
      s->write("RTSP/1.0 200 OK\r\nCSeq: " + field("CSeq") + "\r\nSession: DEADBEEF;timeout = 90\r\nTransport: server_port=" + QByteArray::number(port)
               + "\r\n\r\n" + (ask.startsWith("DESCRIBE") ? "a=x-ss-general.featureFlags:0\r\n" : ""));
      s->disconnectFromHost();
    }

    void serveMedia() {
      enet_initialize();
      sockaddr_in any {};
      any.sin_family = AF_INET;
      any.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
      ENetAddress a;
      enet_address_set_address(&a, reinterpret_cast<sockaddr *>(&any), sizeof any);
      enet_address_set_port(&a, 0);
      ENetHost *h = enet_host_create(AF_INET, &a, 4, 0x30, 0, 0);
      sockaddr_in mine {};
      int len = sizeof mine;
      getsockname(h->socket, reinterpret_cast<sockaddr *>(&mine), &len);
      const SOCKET video = socket(AF_INET, SOCK_DGRAM, 0);
      bind(video, reinterpret_cast<sockaddr *>(&any), sizeof any);
      u_long nonblocking = 1;
      ioctlsocket(video, FIONBIO, &nonblocking);
      controlPort = ntohs(mine.sin_port);
      getsockname(video, reinterpret_cast<sockaddr *>(&mine), &len);
      videoPort = ntohs(mine.sin_port);
      while (!stop) {
        ENetEvent e;
        while (enet_host_service(h, &e, 5) > 0) {
          if (e.type == ENET_EVENT_TYPE_CONNECT) {
            ++control;
          } else if (e.type == ENET_EVENT_TYPE_RECEIVE) {
            enet_packet_destroy(e.packet);
          }
        }
        char junk[64];
        while (recv(video, junk, sizeof junk, 0) > 0) {
        }
      }
      closesocket(video);
      enet_host_destroy(h);
    }
  };

  /// 一步：先做 act，再等到 done 为真（最多 ms 毫秒）。串流时主线程在 moonlight 的事件循环里，不能站着等，只能靠定时器一步步走
  struct Step {
    const char *what;
    std::function<void()> act;
    std::function<bool()> done;
    int ms = 3000;
  };

  void run(std::vector<Step> steps) {
    std::size_t at = 0;
    bool acted = false;
    QElapsedTimer t;
    QTimer tick;
    QObject::connect(&tick, &QTimer::timeout, [&] {
      if (at >= steps.size()) {
        return;
      }
      if (!acted) {
        acted = true;
        t.start();
        steps[at].act();
        return;
      }
      const bool ok = steps[at].done();
      if (ok || t.elapsed() > steps[at].ms) {
        check(ok, (std::string(steps[at].what) + "（" + std::to_string(t.elapsed()) + " 毫秒）").c_str());
        ++at;
        acted = false;
      }
    });
    tick.start(20);
    while (at < steps.size()) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
  }
}  // namespace

int main(int argc, char **argv) {
  out.open(argv[1]);
  SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  SDL_SetMainReady();
  QTemporaryDir tmp;
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
  QCoreApplication::setOrganizationName("test");
  QCoreApplication::setApplicationName("test");
  QGuiApplication app(argc, argv);
  QGuiApplication::setQuitOnLastWindowClosed(false);
  QQuickWindow window;
  auto *prefs = StreamingPreferences::get();
  prefs->windowMode = StreamingPreferences::WM_WINDOWED;
  prefs->absoluteMouseMode = true;
  prefs->gamepadMouse = false;

  Host host;
  const QSslCertificate cert(IdentityManager::get()->getCertificate(), QSsl::Pem);
  NvHTTP http(NvAddress(QStringLiteral("127.0.0.1"), 1), host.serverPort(), cert, true);
  NvComputer pc(http, QStringLiteral("<root status_code=\"200\"><HttpsPort>%1</HttpsPort><appversion>7.1.431.-1</appversion>"
                                     "<ServerCodecModeSupport>1</ServerCodecModeSupport></root>").arg(host.serverPort()));
  pc.activeAddress = NvAddress(QStringLiteral("127.0.0.1"), 1);
  pc.activeHttpsPort = host.serverPort();
  pc.serverCert = cert;
  pc.currentGameId = 0;

  HWND w = nullptr;
  int shown = 0, errors = 0;
  bool finished = false, wasSeen = false;
  QJsonObject frame {{"x", 120}, {"y", 80}, {"w", 900}, {"h", 640}, {"max", false}};
  Session::s_MeridianDeskPlace = [&](void *native) {
    w = static_cast<HWND>(native);
    return applyFrame(native, frame);
  };
  Session::s_MeridianDeskShown = [&] { ++shown; };
  const auto start = [&] {
    finished = false;
    NvApp game;
    game.id = 7;
    game.name = "Desktop";
    auto *session = new Session(&pc, game);
    QObject::connect(session, &Session::sessionFinished, &window, [&] { finished = true; });
    const auto failed = [&](const QString &t) { ++errors; out << "     " << t.toStdString() << std::endl; };
    QObject::connect(session, &Session::displayLaunchError, &window, failed);
    QObject::connect(session, &Session::stageFailed, &window, failed);
    QObject::connect(session, &Session::readyForDeletion, session, &QObject::deleteLater);
    if (!session->initialize(&window)) {
      failed("initialize 没成");
    }
    session->start();
  };
  // 本进程的串流窗口（标题带产品名），不管露没露出来
  const auto find = [&] {
    struct Found { HWND h = nullptr; } f;
    EnumWindows([](HWND h, LPARAM p) -> BOOL {
      DWORD pid = 0;
      wchar_t cls[32] {};
      GetWindowThreadProcessId(h, &pid);
      GetClassNameW(h, cls, 32);
      wchar_t title[64] {};
      GetWindowTextW(h, title, 64);
      if (pid == GetCurrentProcessId() && std::wstring(cls) == L"SDL_app" && std::wstring(title).find(L"Meridian Desk") != std::wstring::npos) {
        reinterpret_cast<Found *>(p)->h = h;
      }
      return TRUE;
    }, reinterpret_cast<LPARAM>(&f));
    return f.h;
  };
  const auto seen = [&] { const HWND h = find(); return h && IsWindowVisible(h); };
  const auto placed = [&] { return seen() && w == find() && frameOf(w) == frame; };
  const auto full = [&] {
    MONITORINFO m {sizeof m};
    RECT r {};
    GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &m);
    GetWindowRect(w, &r);
    return seen() && EqualRect(&r, &m.rcMonitor);
  };
  const auto after = [&](int ms, std::function<bool()> what) {
    auto t = std::make_shared<QElapsedTimer>();
    return [=] {
      if (!t->isValid()) {
        t->start();
      }
      return t->elapsed() > ms && what();
    };
  };
  const auto background = [&](bool on, bool fullscreen = false) { return [=] { Session::setMeridianDeskBackground(on, fullscreen); }; };
  QTimer watch;  // “一直没露出来”要一直看着
  QObject::connect(&watch, &QTimer::timeout, [&] { wasSeen |= seen(); });
  watch.start(5);

  window.setWindowStates(Qt::WindowMaximized);  // 外层窗口最大化着：在后台开的流不能因此自己跳出来
  run({
    {"在后台开流：窗口建好了", [&] { Session::setMeridianDeskBackground(true); start(); }, [&] { return find() && host.control == 1; }, 9000},
    {"一直没露出来，也没说露出来了", [] {}, after(700, [&] { return !wasSeen && shown == 0; })},
    {"叫出来：摆在给的位置", background(false), [&] { return placed() && shown == 1; }},
    {"换到后面：藏起来", background(true), [&] { return !seen(); }},
    {"挪了位置再叫出来", [&] { frame["x"] = 300; frame["w"] = 1000; Session::setMeridianDeskBackground(false); }, [&] { return placed() && shown == 2; }},
    {"藏起来", background(true), [&] { return !seen(); }},
    {"叫出来就是最大化的", [&] { frame["max"] = true; Session::setMeridianDeskBackground(false); }, [&] { return seen() && IsZoomed(w) && shown == 3; }},
    {"藏起来", background(true), [&] { return !seen(); }},
    {"再叫出来是普通窗口，回到原来的位置", [&] { frame["max"] = false; Session::setMeridianDeskBackground(false); }, [&] { return placed() && !IsZoomed(w); }},
    {"连着换走又换回：停在前面", [&] { Session::setMeridianDeskBackground(true); Session::setMeridianDeskBackground(false); }, after(300, placed)},
    {"藏着也能断开", [&] { Session::setMeridianDeskBackground(true); Session::get()->interrupt(); }, [&] { return finished && !find(); }, 6000},
  });
  window.setWindowStates(Qt::WindowNoState);
  run({
    {"别的标签正全屏：新开的这台直接全屏", [&] { shown = 0; Session::setMeridianDeskBackground(false, true); start(); }, [&] { return host.control == 2 && full() && shown == 1; }, 9000},
    {"全屏着藏起来", background(true), [&] { return !seen(); }},
    {"回来还是全屏", background(false, true), full},
    {"藏起来", background(true), [&] { return !seen(); }},
    {"别的标签退出了全屏：回来是窗口，在给的位置", background(false), placed},
    {"藏起来", background(true), [&] { return !seen(); }},
    {"回来又是全屏", background(false, true), full},
    {"在这台上退出全屏：缩回给的位置和大小", [&] { Session::get()->requestWindowAction(Session::MeridianDeskToggleFullscreen); }, after(300, placed)},
    {"断开", [&] { Session::get()->interrupt(); }, [&] { return finished && !find(); }, 6000},
  });
  check(errors == 0, "没报错");

  out << (failures ? "FAILED " : "PASS ") << failures << std::endl;
  out.close();
  std::_Exit(failures ? 1 : 0);  // moonlight 的全局对象按它自己的 main 收尾，这里不替它收
}
