// T-R044-1（控制端视图模型）：真的 SessionModel 接一条假的组网服务连接，看显示器清单和「显示缩放」按约定走：
// 放行和会话中推来的清单整份替换、先于按屏幕定画质；屏幕插拔、睡醒以后还认得正在看的是哪块；改缩放时等对方答复、只认对方清单里的现值；晚到的答复不串到下一次连接。
// 由 tools/dev/session_scale_test.py 编译，和已经编好的主界面目标文件链接。不开窗口（offscreen）、不碰用户的设置和剪贴板。
#define SDL_MAIN_HANDLED  // sessionmodel.h 带进来的 SDL.h 会把 main 改名成 SDL_main
#include <iostream>

#include <QAbstractGrpcChannel>
#include <QAtomicInt>
#include <QGrpcOperationContext>
#include <QGrpcStatus>
#include <QGuiApplication>
#include <QHash>
#include <QPointer>
#include <QProtobufSerializer>
#include <QSettings>
#include <QTemporaryDir>

#include "devices/devicesmodel.h"
#include "session/sessionmodel.h"

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  int failures = 0;

  void check(bool ok, const char *what, int line) {
    std::cout << (ok ? "ok   " : "FAIL ") << line << " " << what << "\n";
    failures += ok ? 0 : 1;
  }
#define CHECK(x) check((x), #x, __LINE__)

  /// 假的组网服务：记下每个一元调用的请求，答复由测试决定什么时候给、给什么；Connect 流的更新由测试推
  class FakeService: public QAbstractGrpcChannel {
  public:
    std::shared_ptr<QAbstractProtobufSerializer> serializer() const override { return m_serializer; }

    /// 按方法名记下的请求
    QHash<QString, QList<QByteArray>> requests;
    /// 还没答复的调用
    QHash<QString, QList<QPointer<QGrpcOperationContext>>> waiting;
    /// 最近一次 Connect 的流
    QPointer<QGrpcOperationContext> stream;

    void answer(const QString &method, const pb::Result &r) {
      auto ctx = waiting[method].takeFirst();
      emit ctx->messageReceived(m_serializer->serialize(&r));
      emit ctx->finished(QGrpcStatus {QtGrpc::StatusCode::Ok});
      QCoreApplication::processEvents();
    }
    void breakCall(const QString &method) {
      emit waiting[method].takeFirst()->finished(QGrpcStatus {QtGrpc::StatusCode::Unavailable});
      QCoreApplication::processEvents();
    }
    void push(const pb::ConnectUpdate &u) {
      emit stream->messageReceived(m_serializer->serialize(&u));
      QCoreApplication::processEvents();
    }

  private:
    void call(QGrpcOperationContext *ctx, QByteArray &&data) override {
      requests[QString(ctx->method())].append(data);
      waiting[QString(ctx->method())].append(ctx);
    }
    void serverStream(QGrpcOperationContext *ctx, QByteArray &&) override { stream = ctx; }
    void clientStream(QGrpcOperationContext *, QByteArray &&) override {}
    void bidiStream(QGrpcOperationContext *, QByteArray &&) override {}

    std::shared_ptr<QProtobufSerializer> m_serializer = std::make_shared<QProtobufSerializer>();
  };

  pb::DisplayScale percent(unsigned p) {
    pb::DisplayScale s;
    s.setPercent(p);
    return s;
  }
  pb::DisplayScale looksLike(unsigned w, unsigned h) {
    pb::DisplayScale s;
    s.setLooksLikeWidth(w);
    s.setLooksLikeHeight(h);
    return s;
  }
  pb::Display display(unsigned index, bool primary, unsigned w, unsigned h) {
    pb::Display d;
    d.setIndex(index);
    d.setPrimary(primary);
    d.setName(QStringLiteral("显示器 %1").arg(index));
    d.setWidth(w);
    d.setHeight(h);
    return d;
  }
  pb::Display winDisplay(unsigned index, bool primary, unsigned w, unsigned h, unsigned current) {
    pb::Display d = display(index, primary, w, h);
    d.setScale(percent(current));
    d.setRecommendedScale(percent(150));
    d.setScaleSteps({percent(100), percent(125), percent(150), percent(175)});
    return d;
  }

  pb::ConnectUpdate grant(const QString &id, const QList<pb::Display> &displays) {
    pb::Grant g;
    g.setDisplays(displays);
    pb::ConnectUpdate u;
    u.setRequestId(id);
    u.setGrant(g);
    return u;
  }
  pb::ConnectUpdate changed(const QList<pb::Display> &displays) {
    pb::DisplayList l;
    l.setDisplays(displays);
    pb::ConnectUpdate u;
    u.setDisplays(l);
    return u;
  }
  pb::ConnectUpdate ended() {
    pb::Result e;
    e.setCode(QStringLiteral("ENDED_BY_HOST"));
    pb::ConnectUpdate u;
    u.setEnded(e);
    return u;
  }
  pb::Result result(const QString &code) {
    pb::Result r;
    r.setCode(code);
    return r;
  }

  /// 第 display 块（清单里的位置）、第 step 档
  QVariantMap stepOf(const SessionModel &m, int display, int step) {
    return m.displays().at(display).toMap().value("scaleSteps").toList().at(step).toMap();
  }
  /// 第 display 块现在用的那一档的文字；没有一档标着现值时为空
  QString currentOf(const SessionModel &m, int display) {
    for (const QVariant &s : m.displays().at(display).toMap().value("scaleSteps").toList()) {
      if (s.toMap().value("isCurrent").toBool()) {
        return s.toMap().value("text").toString();
      }
    }
    return {};
  }

  void testMaps() {
    std::cout << "== 每一档的文字和标记\n";
    pb::Display mac = display(1, true, 2880, 1800);
    mac.setScale(looksLike(1680, 1050));
    mac.setRecommendedScale(looksLike(1440, 900));
    mac.setScaleSteps({looksLike(1280, 800), looksLike(1440, 900), looksLike(1680, 1050)});
    pb::Display custom = winDisplay(2, false, 1920, 1080, 100);
    custom.clearScale();  // 正用着自定义缩放：读不出是哪一档
    const QVariantList out = displayMaps({mac, custom, display(3, false, 1920, 1080)});
    const QVariantList steps = out[0].toMap()["scaleSteps"].toList();
    CHECK(steps.size() == 3);
    CHECK(steps[1].toMap()["text"].toString() == QStringLiteral("1440 × 900"));
    CHECK(steps[1].toMap()["isRecommended"].toBool() && !steps[1].toMap()["isCurrent"].toBool());
    CHECK(steps[2].toMap()["isCurrent"].toBool() && !steps[2].toMap()["isRecommended"].toBool());
    const QVariantList win = out[1].toMap()["scaleSteps"].toList();
    CHECK(win[1].toMap()["text"].toString() == QStringLiteral("125%"));
    for (const QVariant &s : win) {
      CHECK(!s.toMap()["isCurrent"].toBool());
    }
    CHECK(out[2].toMap()["scaleSteps"].toList().isEmpty());
  }
}  // namespace

int main(int argc, char **argv) {
  std::cout << std::unitbuf;  // 中途崩掉时，前面哪一处没过也要看得到
  qputenv("QT_QPA_PLATFORM", "offscreen");  // 不出窗口；剪贴板也是进程自己的，不碰用户的
  qputenv("MERIDIANDESK_IPC", "127.0.0.1:1");  // 这两个一起设才走替身画面（SessionModel::fakeStream），不开 moonlight
  qputenv("MERIDIANDESK_FAKE_STREAM", "1");
  QTemporaryDir settings;
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
  QCoreApplication::setOrganizationName("meridiandesk-test");
  QCoreApplication::setApplicationName("session_scale_test");
  QGuiApplication app(argc, argv);

  testMaps();

  auto service = std::make_shared<FakeService>();
  ipc().attachChannel(service);
  SessionModel m;
  QStringList notices;
  int displaysChanged = 0, streams = 0;
  QObject::connect(&m, &SessionModel::notice, [&](const QString &t) { notices << t; });
  QObject::connect(&m, &SessionModel::displaysChanged, [&] { ++displaysChanged; });
  QObject::connect(&m, &SessionModel::streamReady, [&] { ++streams; });

  std::cout << "== 放行里的清单换掉设备列表里的，并且先于按屏幕定画质\n";
  m.connectTo("d1", "PC", {{"displays", displayMaps({winDisplay(1, true, 1920, 1080, 100)})}});
  CHECK(currentOf(m, 0) == QStringLiteral("100%"));
  service->push(grant("r1", {winDisplay(1, false, 1920, 1080, 100), winDisplay(2, true, 2560, 1440, 150)}));
  CHECK(m.phase() == SessionModel::Streaming);
  CHECK(m.displays().size() == 2);
  CHECK(m.currentDisplay() == 2);
  CHECK(currentOf(m, 1) == QStringLiteral("150%"));
  CHECK(m.quality()["width"].toInt() == 2560 && m.quality()["height"].toInt() == 1440);

  std::cout << "== 会话中清单变了：只换数据，不重开流\n";
  displaysChanged = 0;
  service->push(changed({winDisplay(1, false, 1920, 1080, 100), winDisplay(2, true, 3840, 2160, 175)}));
  CHECK(displaysChanged == 1);
  CHECK(currentOf(m, 1) == QStringLiteral("175%"));
  CHECK(m.displays().at(1).toMap()["width"].toInt() == 3840);
  CHECK(m.currentDisplay() == 2);
  CHECK(m.quality()["width"].toInt() == 2560);
  service->push(changed({winDisplay(1, false, 1920, 1080, 100), winDisplay(2, true, 3840, 2160, 175)}));
  CHECK(displaysChanged == 1);  // 同一份清单（重连接回后补发的）不惊动界面

  std::cout << "== 改缩放：等对方答复，现值只认对方的清单\n";
  const QString method = QStringLiteral("SetDisplayScale");
  m.setDisplayScale(2, stepOf(m, 1, 3));  // 就是现在这一档
  CHECK(service->requests[method].isEmpty() && !m.scaleBusy());
  m.setDisplayScale(2, stepOf(m, 1, 1));
  CHECK(m.scaleBusy());
  m.setDisplayScale(2, stepOf(m, 1, 0));  // 上一次还没答复
  CHECK(service->requests[method].size() == 1);
  pb::SetDisplayScaleRequest req;
  CHECK(QProtobufSerializer().deserialize(&req, service->requests[method][0]));
  CHECK(req.requestId() == QStringLiteral("r1") && req.displayIndex() == 2 && req.scale().percent() == 125);
  service->answer(method, result({}));
  CHECK(!m.scaleBusy());
  CHECK(notices == QStringList {QStringLiteral("缩放已改成125%")});
  CHECK(currentOf(m, 1) == QStringLiteral("175%"));  // 对方的清单还没到
  service->push(changed({winDisplay(1, false, 1920, 1080, 100), winDisplay(2, true, 3840, 2160, 125)}));
  CHECK(currentOf(m, 1) == QStringLiteral("125%"));

  std::cout << "== 没改成\n";
  notices.clear();
  m.setDisplayScale(2, stepOf(m, 1, 0));
  service->answer(method, result(QStringLiteral("SCALE_FAILED")));
  CHECK(!m.scaleBusy() && notices == QStringList {codeText("SCALE_FAILED")});
  notices.clear();
  m.setDisplayScale(2, stepOf(m, 1, 0));
  service->breakCall(method);
  CHECK(!m.scaleBusy() && notices == QStringList {codeText("UNAVAILABLE")});
  CHECK(currentOf(m, 1) == QStringLiteral("125%"));

  std::cout << "== 等答复时会话结束：晚到的答复不算到下一次连接头上\n";
  notices.clear();
  m.setDisplayScale(2, stepOf(m, 1, 0));
  service->push(ended());
  m.dismiss();
  m.connectDirect("code", "123456");
  CHECK(m.displays().isEmpty() && !m.scaleBusy());
  service->push(grant("r2", {winDisplay(1, true, 1280, 720, 100)}));  // 用连接码连的：清单只从放行里来
  CHECK(m.phase() == SessionModel::Streaming && m.currentDisplay() == 1);
  CHECK(m.quality()["width"].toInt() == 1280);
  m.setDisplayScale(1, stepOf(m, 0, 2));
  service->answer(method, result({}));  // 上一次连接的那个
  CHECK(m.scaleBusy() && notices.isEmpty());
  service->answer(method, result({}));
  CHECK(!m.scaleBusy() && notices == QStringList {QStringLiteral("缩放已改成150%")});
  service->push(ended());
  m.dismiss();

  std::cout << "== 屏幕睡着时连上：放行里那块没有尺寸、也不是主显示器，醒来后要认得正在看它\n";
  // 认不得的话，单屏的被控端整次会话都没有显示器按钮，也调不了缩放（用户的日志里有一次就是这样连的）
  m.connectDirect("code", "123456");
  service->push(grant("r4", {display(1, false, 0, 0)}));
  CHECK(m.currentDisplay() == 0);
  service->push(changed({winDisplay(1, true, 3840, 2160, 150)}));
  CHECK(m.currentDisplay() == 1);

  std::cout << "== 插拔屏幕：编号不重排，正在看的那块没拔就不动；拔了，对方改推清单里的第一块\n";
  // 三块屏幕，正在看第 2 块
  const auto left = winDisplay(1, true, 1920, 1080, 100), middle = winDisplay(2, false, 2560, 1440, 125), right = winDisplay(3, false, 3840, 2160, 150);
  service->push(changed({left, middle, right}));
  m.switchDisplay(2);
  service->answer(QStringLiteral("SwitchDisplay"), result({}));
  CHECK(m.currentDisplay() == 2);
  int modelChanged = 0;
  const auto counting = QObject::connect(&m, &SessionModel::changed, [&] { ++modelChanged; });
  const auto rightPrimary = winDisplay(3, true, 3840, 2160, 150);
  service->push(changed({middle, rightPrimary}));  // 拔掉第 1 块
  CHECK(m.currentDisplay() == 2 && modelChanged == 0);
  service->push(changed({left, middle, right}));  // 插回来
  CHECK(m.currentDisplay() == 2);
  service->push(changed({}));  // 偶尔报一次空的，马上又有了：切过去的那块不能丢
  service->push(changed({left, middle, right}));
  CHECK(m.currentDisplay() == 2 && modelChanged == 0);
  service->push(changed({winDisplay(1, false, 1920, 1080, 100), rightPrimary}));  // 正在看的拔了，主显示器是第 3 块
  CHECK(m.currentDisplay() == 1 && modelChanged == 1);
  QObject::disconnect(counting);
  service->push(ended());
  m.dismiss();

  std::cout << "== 旧版被控端：放行里没有清单，用设备列表里的\n";
  m.connectTo("d1", "PC", {{"displays", displayMaps({display(1, true, 1920, 1080)})}});
  service->push(grant("r3", {}));
  CHECK(m.displays().size() == 1 && m.quality()["width"].toInt() == 1920);
  CHECK(streams == 0);

  std::cout << (failures ? "FAIL " : "PASS ") << failures << " 处没过\n";
  return failures ? 1 : 0;
}
