// 本机服务断开后设备的样子、日志文件夹、默认码率（bugfix.md 2026-12-30）。由 devices_test.py 编译运行，测的是要发布的那份目标文件。
#include "devices/devicesmodel.h"
#include "session/sessionmodel.h"
#include "settings/streamingpreferences.h"

#include <QAtomicInt>
#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <iostream>

#undef main  // SDL 把 main 改了名
QAtomicInt g_AsyncLoggingEnabled;  // 本来在 moonlight 的 main.cpp 里

using namespace meridiandesk::app;

static int failures = 0;
#define CHECK(x) \
  do { \
    if (!(x)) { \
      ++failures; \
      std::cout << "FAIL " << __LINE__ << ": " #x << std::endl; \
    } \
  } while (0)

int main(int argc, char *argv[]) {
  QCoreApplication app(argc, argv);
  QTemporaryDir tmp;
  // 设置写进临时目录，不读也不写用户自己的
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, tmp.path());
  QCoreApplication::setOrganizationName("md-test");
  QCoreApplication::setApplicationName("md-test");

  // 断开前直连、能连；断开后不知道
  pb::Device d;
  d.setId_proto("a");
  d.setName("MacBook Pro");
  d.setOnline(true);
  d.setCanConnect(true);
  pb::Link link;
  link.setKind("direct");
  link.setLatencyMs(12);
  d.setLink(link);
  CHECK(deviceStatusKind(d) == "direct");
  const pb::Device gone = unknownDevice(d);
  CHECK(gone.name() == "MacBook Pro" && !gone.canConnect() && !gone.online() && gone.link().kind().isEmpty());
  CHECK(deviceStatusKind(gone) == "neutral" && deviceStatusText(gone) == QStringLiteral("状态未知"));
  d.setIsSelf(true);
  CHECK(deviceStatusKind(unknownDevice(d)) == "neutral" && deviceStatusText(unknownDevice(d)) == QStringLiteral("状态未知"));

  // 本机正被控制：和别的电脑一样写谁在控制，不再写“可被控”
  d.setLabel("busy");
  d.setControlledBy(QStringLiteral("alice（书房电脑）"));
  CHECK(deviceStatusKind(d) == "busy" && deviceStatusText(d) == QStringLiteral("正在被 alice（书房电脑）控制"));

  // 日志文件夹：新名字优先，没有时用旧名字，都没有时给上级
  const QDir root(tmp.path());
  CHECK(diagnosticsDir(tmp.path()) == root.absolutePath());
  root.mkpath("onedesk/logs");
  CHECK(diagnosticsDir(tmp.path()).endsWith("/onedesk/logs"));
  root.mkpath("Meridian Desk/logs");
  CHECK(diagnosticsDir(tmp.path()).endsWith("/Meridian Desk/logs"));

  // 码率：没定过是自动；只改帧率、分辨率不算定过；定低了也算；能恢复；旧版本存着的非默认值算定过
  {
    SessionModel m;
    CHECK(m.autoBitrate());
    m.setDefaultQuality(1920, 1080, 120, 20000);
    CHECK(m.autoBitrate());
    m.setDefaultQuality(1920, 1080, 120, 10000);
    CHECK(!m.autoBitrate());
    m.setDefaultQuality(1920, 1080, 120, 20000);  // 自己选了 20，也是定过
    CHECK(!m.autoBitrate());
    m.resetBitrate();
    CHECK(m.autoBitrate() && m.defaultQuality().value("bitrateKbps").toInt() == 20000);
    QSettings().remove("meridiandesk/bitrateChosen");
    StreamingPreferences::get()->bitrateKbps = 15000;
    CHECK(!m.autoBitrate());
    m.setMatchDisplay(false);
    m.resetBitrate();
    CHECK(!m.autoBitrate());  // 分辨率自己选的，码率就是存着的那个
  }

  std::cout << (failures ? "FAILED " : "PASS ") << failures << std::endl;
  return failures ? 1 : 0;
}
