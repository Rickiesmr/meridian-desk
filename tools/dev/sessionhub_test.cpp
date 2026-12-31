// 主程序的标签管理（specs/006 R-606、R-608）：真的 SessionHub，画面进程由本测试程序自己扮（SessionHub 起的就是“和自己一样的程序”）。
// 查时序上凑巧的情况，界面冒烟点不出来：一台等着关、接替它的那台还没露出来就也断开了。由 sessionhub_test.py 编译。
// 扮的那头听话：followLink 的 linkKind 当口令，mute = 以后叫出来不回话，close = 请求关掉自己，crash = 当场退出，
// busy = 报有文件没传完。收到的消息一行一条记在 <自己名字>.log。
#define SDL_MAIN_HANDLED
#include <cstdlib>
#include <iostream>

#include <QAtomicInt>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTimer>
#include <QWindow>

#include "session/sessionhub.h"
#include "session/tabchannel.h"

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  int failures = 0;

  void check(bool ok, const char *what, int line) {
    std::cout << (ok ? "ok   " : "FAIL ") << line << " " << what << std::endl;
    failures += ok ? 0 : 1;
  }
#define CHECK(x) check((x), #x, __LINE__)

  bool waitFor(const std::function<bool()> &done, int ms = 5000) {
    QElapsedTimer t;
    t.start();
    while (!done() && t.elapsed() < ms) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
    return done();
  }

  /// 扮画面进程；收到“断开”时在 MD_TEST_DIR 里留一个以自己名字命名的文件
  int actAsSession(const QString &env) {
    QLocalSocket socket;
    QString name;
    bool mute = false;
    int transfers = 0;
    const auto state = [&](int phase) { sendMessage(&socket, "state", {{"phase", phase}, {"name", name}, {"transfers", transfers}}); };
    const auto note = [&](const QString &what) {
      if (QFile log(QDir(qEnvironmentVariable("MD_TEST_DIR")).filePath(name + ".log")); !name.isEmpty() && log.open(QIODevice::Append)) {
        log.write(what.toUtf8() + '\n');
      }
    };
    onMessage(&socket, &socket, [&](const QString &type, const QJsonObject &body) {
      note(type);
      if (type == "connect") {
        name = body.value("id").toString();
        state(SessionModel::Asking);
        state(SessionModel::Streaming);
      } else if (type == "show" && !mute) {
        QTimer::singleShot(100, &socket, [&] { note("shown"); sendMessage(&socket, "shown"); });
      } else if (type == "device") {
        const QString order = body.value("linkKind").toString();
        mute |= order == "mute";
        if (order == "busy") {
          transfers = 2;
          state(SessionModel::Streaming);
        } else if (order == "close") {
          sendMessage(&socket, "close", {{"id", env.section('/', -1)}, {"sure", transfers == 0}});
        } else if (order == "crash") {
          std::_Exit(3);
        }
      } else if (type == "disconnect") {
        QFile(QDir(qEnvironmentVariable("MD_TEST_DIR")).filePath(name)).open(QIODevice::WriteOnly);
        state(SessionModel::Idle);
      } else if (type == "quit") {
        QCoreApplication::exit(0);
      }
    });
    QObject::connect(&socket, &QLocalSocket::disconnected, &socket, [] { QCoreApplication::exit(0); });
    socket.connectToServer(env.section('/', 0, -2));
    if (!socket.waitForConnected(5000)) {
      return 1;
    }
    sendMessage(&socket, "hello", {{"id", env.section('/', -1)}});
    return QCoreApplication::exec();
  }
}  // namespace

int main(int argc, char **argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  const QString env = qEnvironmentVariable(kSessionEnv);
  QGuiApplication app(argc, argv);
  if (!env.isEmpty()) {
    return actAsSession(env);
  }
  QTemporaryDir dir;
  qputenv("MD_TEST_DIR", dir.path().toUtf8());
  auto owned = std::make_unique<SessionHub>();
  SessionHub &hub = *owned;
  int mainShown = 0;
  QObject::connect(&hub, &SessionHub::showMain, [&] { ++mainShown; });
  const auto connectBoth = [&] {
    for (const QString id : {"a", "b"}) {
      QFile::remove(dir.filePath(id));
      hub.connectTo(id, id, {});
      waitFor([&] { return hub.controllingIds().contains(id); });
    }
    return hub.count() == 2;
  };
  const auto tell = [&](const QString &id, const QString &order) { hub.followLink({{"id", id}, {"linkKind", order}}); };
  const auto disconnected = [&](const QString &id) { return QFile::exists(dir.filePath(id)); };

  std::cout << "== 关掉甲，接替它的乙还没露出来，乙也断开了：甲不能留着没人管" << std::endl;
  CHECK(connectBoth());
  hub.showDevice("a");
  tell("b", "mute");
  tell("a", "close");
  CHECK(waitFor([&] { return hub.count() == 1; }));
  hub.disconnectDevice("b");
  CHECK(waitFor([&] { return disconnected("a") && disconnected("b"); }));
  CHECK(hub.count() == 0 && mainShown > 0);

  std::cout << "== 同上，乙是崩溃的" << std::endl;
  CHECK(connectBoth());
  hub.showDevice("a");
  tell("b", "mute");
  tell("a", "close");
  CHECK(waitFor([&] { return hub.count() == 1; }));
  tell("b", "crash");
  CHECK(waitFor([&] { return disconnected("a"); }));
  CHECK(waitFor([&] { return hub.count() == 0; }));

  std::cout << "== 换过去的那台一直不回话：等一会儿照样把关掉的断开" << std::endl;
  CHECK(connectBoth());
  hub.showDevice("a");
  tell("b", "mute");
  tell("a", "close");
  CHECK(waitFor([&] { return disconnected("a"); }) && hub.controllingIds() == QStringList {"b"});
  tell("b", "crash");
  CHECK(waitFor([&] { return hub.count() == 0 && hub.phase() == SessionModel::Failed && !hub.message().isEmpty(); }));

  const auto log = [&](const QString &id) {
    QFile f(dir.filePath(id + ".log"));
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).split('\n', Qt::SkipEmptyParts) : QStringList();
  };

  std::cout << "== 要关的那台有文件没传完：已经在前面就直接问，不再抢一次激活；没在看的先露出来再问" << std::endl;
  CHECK(connectBoth());
  tell("a", "busy");
  tell("b", "busy");
  waitFor([] { return false; }, 300);
  qsizetype shows = log("b").count("show");
  tell("b", "close");
  CHECK(waitFor([&] { return log("b").contains("ask"); }) && log("b").count("show") == shows);
  tell("a", "close");
  CHECK(waitFor([&] { return log("a").contains("ask"); }));
  CHECK(log("a").lastIndexOf("shown") > log("a").lastIndexOf("show") && log("a").lastIndexOf("ask") > log("a").lastIndexOf("shown"));

  std::cout << "== 设备列表正用着时断开当前这台：另一台不跳出来，关掉设备列表时才露面" << std::endl;
  QWindow list;
  hub.setMainWindow(&list);
  list.show();
  list.requestActivate();
  CHECK(waitFor([&] { return list.isActive(); }));
  shows = log("b").count("show");
  hub.disconnectDevice("a");
  CHECK(waitFor([&] { return hub.count() == 1; }));
  waitFor([] { return false; }, 300);
  CHECK(log("b").count("show") == shows);
  list.hide();  // 关掉设备列表就是先藏它、再叫出当前那台（MainWindow.qml）
  hub.showCurrent();
  CHECK(waitFor([&] { return log("b").count("show") == shows + 1; }));
  hub.disconnectDevice("b");
  CHECK(waitFor([&] { return hub.count() == 0; }));
  hub.setMainWindow(nullptr);

  std::cout << (failures ? "FAIL " : "PASS ") << failures << std::endl;
  std::cout.flush();
  owned.reset();  // 套接字断了扮的那头自己退；等它们走了，编译脚本才删得掉程序
  waitFor([] { return false; }, 1000);
  std::_Exit(failures ? 1 : 0);
}
