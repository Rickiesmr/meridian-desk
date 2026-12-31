// 标签页的几块逻辑（specs/006 T-R604-1、T-R605-2，R-603、R-606 换到谁）。由 session_tabs_test.py 编译，和已经编好的主界面目标文件链接。
// 用 Qt 的 offscreen 平台：它的剪贴板只在本进程里，不碰用户的系统剪贴板；设置写在临时目录。
#define SDL_MAIN_HANDLED
#include <iostream>

#include <QAbstractGrpcChannel>
#include <QAtomicInt>
#include <QClipboard>
#include <QElapsedTimer>
#include <QGrpcOperationContext>
#include <QGuiApplication>
#include <QProtobufSerializer>
#include <QSettings>
#include <QTemporaryDir>

#include "ipc/ipcclient.h"
#include "session/clipboardowner.h"
#include "session/clipboardsync.h"
#include "session/ratelink.h"
#include "session/tabchannel.h"
#include "streaming/session.h"

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

// 串流库记着的“对方是什么”：装成支持边串流边改码率的被控端（meridiandesk_control.c 的 MdHostHasLiveBitrate）
extern "C" int AppVersionQuad[4];
extern "C" uint32_t SunshineFeatureFlags;

namespace {
  int failures = 0;

  void check(bool ok, const char *what, int line) {
    std::cout << (ok ? "ok   " : "FAIL ") << line << " " << what << std::endl;
    failures += ok ? 0 : 1;
  }
#define CHECK(x) check((x), #x, __LINE__)

  /// 假的组网服务：记下推出来的文字，回“成功”
  class FakeService: public QAbstractGrpcChannel {
  public:
    std::shared_ptr<QAbstractProtobufSerializer> serializer() const override { return m_serializer; }
    QStringList pushed;

  private:
    void call(QGrpcOperationContext *ctx, QByteArray &&data) override {
      pb::ClipboardText m;
      m_serializer->deserialize(&m, data);
      pushed << m.text();
      const pb::Result ok;
      QMetaObject::invokeMethod(ctx, [ctx, reply = m_serializer->serialize(&ok)] {
        emit ctx->messageReceived(reply);
        emit ctx->finished({});
      }, Qt::QueuedConnection);
    }
    void serverStream(QGrpcOperationContext *, QByteArray &&) override {}
    void clientStream(QGrpcOperationContext *, QByteArray &&) override {}
    void bidiStream(QGrpcOperationContext *, QByteArray &&) override {}
    std::shared_ptr<QProtobufSerializer> m_serializer = std::make_shared<QProtobufSerializer>();
  };

  bool waitFor(const std::function<bool()> &cond, int ms = 3000) {
    QElapsedTimer t;
    t.start();
    while (!cond() && t.elapsed() < ms) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return cond();
  }

  void spin(int ms) { waitFor([] { return false; }, ms); }
}  // namespace

int main(int argc, char **argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QTemporaryDir dir;
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
  QGuiApplication app(argc, argv);
  auto service = std::make_shared<FakeService>();
  ipc().attachChannel(service);
  setClipboardOwnerProbe([] { return false; });  // 剪贴板是假的，“谁放的”看的却是真的系统剪贴板

  {
    std::cout << "== 换到谁：下一台、上一台到头绕回去；关掉一台换到右边，它在最右就换左边" << std::endl;
    const QVariantList tabs {QVariantMap {{"id", "a"}}, QVariantMap {{"id", "b"}}, QVariantMap {{"id", "c"}}};
    CHECK(tabAfter(tabs, "a", 1) == "b" && tabAfter(tabs, "c", 1) == "a" && tabAfter(tabs, "a", -1) == "c");
    CHECK(tabInstead(tabs, "a") == "b" && tabInstead(tabs, "c") == "b");
    CHECK(tabAfter({tabs[0]}, "a", 1).isEmpty() && tabInstead({tabs[0]}, "a").isEmpty() && tabInstead(tabs, "z").isEmpty());
  }

  {
    std::cout << "== 甲、乙都开着，剪贴板只跟在前面的那台同步" << std::endl;
    QClipboard *clip = QGuiApplication::clipboard();
    auto &pushed = service->pushed;
    ClipboardSync s;
    s.setChangeCounter({});
    s.setRequestId("r1");
    s.setPaused(true);
    clip->setText("copied elsewhere");
    spin(300);
    CHECK(pushed.isEmpty());
    s.write("copied just before switching");  // 刚换走时在路上的照收
    CHECK(waitFor([&] { return clip->text() == "copied just before switching"; }));
    spin(2200);
    s.write("from a tab nobody looks at");
    spin(300);
    CHECK(clip->text() == "copied just before switching" && pushed.isEmpty());

    clip->setText("for the next tab");
    spin(100);
    s.setPaused(false);
    CHECK(waitFor([&] { return pushed == QStringList {"for the next tab"}; }));
    s.setPaused(true);
    spin(100);
    s.setPaused(false);
    spin(300);
    CHECK(pushed.size() == 1);  // 离开的时候没变过：不重推
    clip->setText("in front");
    CHECK(waitFor([&] { return pushed.size() == 2; }) && pushed.last() == "in front");
  }

  {
    std::cout << "== 换到后面降到 1.5 兆，回来恢复" << std::endl;
    AppVersionQuad[3] = -1;
    SunshineFeatureFlags = 0x40000000;  // MD_FF_LIVE_BITRATE
    NvApp nvApp;
    Session session(nullptr, nvApp);
    RateLink rate;
    rate.follow(&session, "host", 40000, 60);
    emit session.connectionStarted();
    CHECK(waitFor([&] { return rate.kbps() > 1500; }));
    const int before = rate.kbps();
    rate.setBackground(true);
    CHECK(waitFor([&] { return rate.kbps() == 1500; }));
    rate.setBackground(false);
    CHECK(waitFor([&] { return rate.kbps() == before; }));
    emit session.sessionFinished(0);
    CHECK(waitFor([&] { return rate.kbps() == 0; }));

    rate.setBackground(true);  // 在后面重连：重开的流一开始就是低的
    emit session.connectionStarted();
    CHECK(waitFor([&] { return rate.kbps() == 1500; }));
    rate.setBackground(false);
    CHECK(waitFor([&] { return rate.kbps() == before; }));
    emit session.sessionFinished(0);
    waitFor([&] { return rate.kbps() == 0; });

    SunshineFeatureFlags = 0;  // 旧版被控端：不能改，也不该乱报
    emit session.connectionStarted();
    rate.setBackground(true);
    spin(200);
    CHECK(rate.kbps() == 0);
    emit session.sessionFinished(0);
    spin(100);
  }

  std::cout << (failures ? "FAIL " : "PASS ") << failures << std::endl;
  return failures ? 1 : 0;
}
