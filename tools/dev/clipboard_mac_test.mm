// Mac 真的系统剪贴板：程序在后台（没有切到前台）时，别的程序复制的内容能不能推出去（R-007，bugfix.md 2026-12-29）。
// 由 clipboard_mac_test.py 编译运行。先整份存下用户的剪贴板，测完放回；这台 Mac 一分钟内有人操作过就不测，免得碰上人家正在粘贴。
#define SDL_MAIN_HANDLED
#include <iostream>

#include <QAbstractGrpcChannel>
#include <QAtomicInt>
#include <QElapsedTimer>
#include <QGrpcOperationContext>
#include <QGuiApplication>
#include <QProtobufSerializer>

#include "ipc/ipcclient.h"
#include "session/clipboardsync.h"

#import <AppKit/AppKit.h>

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  /// 假的组网服务：只记推出来的内容
  class FakeService: public QAbstractGrpcChannel {
  public:
    std::shared_ptr<QAbstractProtobufSerializer> serializer() const override { return m_serializer; }
    QList<pb::ClipboardText> pushed;

  private:
    void call(QGrpcOperationContext *, QByteArray &&data) override {
      pb::ClipboardText m;
      m_serializer->deserialize(&m, data);
      pushed << m;
    }
    void serverStream(QGrpcOperationContext *, QByteArray &&) override {}
    void clientStream(QGrpcOperationContext *, QByteArray &&) override {}
    void bidiStream(QGrpcOperationContext *, QByteArray &&) override {}
    std::shared_ptr<QProtobufSerializer> m_serializer = std::make_shared<QProtobufSerializer>();
  };

  bool waitFor(const std::function<bool()> &cond, int ms) {
    QElapsedTimer t;
    t.start();
    while (!cond() && t.elapsed() < ms) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    return cond();
  }

  /// 用系统自带的命令复制，和别的程序复制一样
  void copyElsewhere(const char *command) { std::system(command); }
}  // namespace

int main(int argc, char **argv) {
  if (CGEventSourceSecondsSinceLastEventType(kCGEventSourceStateHIDSystemState, kCGAnyInputEventType) < 60) {
    std::cout << "SKIP 有人在用这台 Mac" << std::endl;
    return 77;
  }
  // 不是 .app 的程序，Qt 启动时会把它切到前台：那样既抢了用户的焦点，也证明不了后台能用
  qputenv("QT_MAC_DISABLE_FOREGROUND_APPLICATION_TRANSFORM", "1");
  QGuiApplication app(argc, argv);
  [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];  // 和后台模式一样：不进程坞、不抢前台
  auto service = std::make_shared<FakeService>();
  ipc().attachChannel(service);

  NSPasteboard *board = NSPasteboard.generalPasteboard;
  NSMutableArray<NSPasteboardItem *> *saved = [NSMutableArray array];
  for (NSPasteboardItem *item in board.pasteboardItems) {
    NSPasteboardItem *copy = [[NSPasteboardItem alloc] init];
    for (NSPasteboardType type in item.types) {
      if (NSData *data = [item dataForType:type]) {
        [copy setData:data forType:type];
      }
    }
    [saved addObject:copy];
  }

  ClipboardSync sync;
  sync.setRequestId("r1");
  copyElsewhere("printf 'copied elsewhere' | pbcopy");
  bool background = !NSApp.active;
  const bool text = waitFor([&] { return service->pushed.size() == 1; }, 2000) && service->pushed.last().text() == "copied elsewhere";
  sync.write(QStringLiteral("对方复制的"));
  const bool written = [[board stringForType:NSPasteboardTypeString] isEqualToString:@"对方复制的"];
  const bool quiet = !waitFor([&] { return service->pushed.size() > 1; }, 1200);
  NSImage *image = [NSImage imageNamed:NSImageNameFolder];
  [board clearContents];
  [board writeObjects:@[image]];  // 本进程写的，但没经过 Qt，和截图工具放图片一样是 TIFF
  const bool picture = waitFor([&] { return service->pushed.size() == 2; }, 3000) && !service->pushed.last().image().isEmpty();
  background = background && !NSApp.active;
  sync.setRequestId({});

  [board clearContents];
  const bool restored = saved.count == 0 || [board writeObjects:saved];

  std::cout << "一直在后台 " << background << "，文字推出去 " << text << "，对方的写进来 " << written << "、没推回去 " << quiet
            << "，图片推出去 " << picture << "，剪贴板放回 " << restored << std::endl;
  const bool ok = background && text && written && quiet && picture && restored;
  std::cout << (ok ? "PASS" : "FAIL") << std::endl;
  return ok ? 0 : 1;
}
