// T-R046-1 的 Mac 版：「控制中心」按钮真的贴在串流窗口的标题栏上（src/app/session/streamwindow_mac.mm）。
// 真的 SDL 窗口、真的 StreamWindow。窗口全透明、不接鼠标、程序不进程坞也不抢前台，用这台 Mac 的人看不到。
// 不测全屏：Mac 的全屏会切换整个桌面空间，会打断用电脑的人；在真机上看（T-R047-5）。由 streamwindow_mac_test.py 编译运行。
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_syswm.h>

#include <iostream>

#include <QAtomicInt>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QRasterWindow>

#import <AppKit/AppKit.h>

#include "session/streamwindow.h"

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  int failures = 0;

  void check(bool ok, const char *what, int line) {
    std::cout << (ok ? "ok   " : "FAIL ") << line << " " << what << std::endl;
    failures += ok ? 0 : 1;
  }
#define CHECK(x) check((x), #x, __LINE__)

  void spin(int ms) {
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
      SDL_PumpEvents();
      QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    }
  }

  void hide(NSWindow *w) {
    w.alphaValue = 0;
    w.ignoresMouseEvents = YES;
  }

  /// 先不显示，变透明了再显示
  SDL_Window *stream(NSWindow **native, int width = 900) {
    SDL_Window *w = SDL_CreateWindow("公司主机", 120, 160, width, 500, SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    SDL_GetWindowWMInfo(w, &info);
    *native = info.info.cocoa.window;
    hide(*native);
    [*native orderBack:nil];
    return w;
  }

  /// 小窗在标题栏里：上下不出去，靠着右端
  bool inTitleBar(NSWindow *host, NSWindow *pill) {
    const NSRect h = host.frame, p = pill.frame;
    const CGFloat bottom = NSMinY(h) + NSHeight([host contentRectForFrameRect:h]);
    std::cout << "     小窗 " << NSStringFromRect(p).UTF8String << "；窗口 " << NSStringFromRect(h).UTF8String << "，标题栏从 " << bottom << " 往上"
              << std::endl;
    return NSMaxY(p) <= NSMaxY(h) && NSMinY(p) >= bottom && NSMaxX(p) <= NSMaxX(h) && NSMaxX(h) - NSMaxX(p) < 20;
  }
}  // namespace

int main(int argc, char **argv) {
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1");
  QGuiApplication app(argc, argv);
  [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
  QGuiApplication::setQuitOnLastWindowClosed(false);
  SDL_SetMainReady();
  CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);

  QRasterWindow pill;
  pill.setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
  pill.setOpacity(0);
  pill.resize(120, 24);
  NSWindow *me = reinterpret_cast<NSView *>(pill.winId()).window;
  StreamWindow follow;
  // 同 TitlePill.qml：present、fullscreen 决定显不显示，不比标题栏高
  QObject::connect(&follow, &StreamWindow::changed, &pill, [&] {
    if (follow.barHeight() > 0) {
      pill.resize(pill.width(), std::min(24, follow.barHeight()));
    }
    pill.setVisible(follow.present() && !follow.fullscreen());
  });
  follow.setOverlay(&pill);
  spin(400);
  CHECK(!pill.isVisible());

  NSWindow *h = nil;
  SDL_Window *w = stream(&h);
  std::cout << "     窗口类名 " << NSStringFromClass(h.class).UTF8String << std::endl;
  follow.setActive(true);
  spin(600);
  CHECK(follow.present() && !follow.fullscreen() && follow.barHeight() > 0 && follow.room() > 300);
  CHECK(pill.isVisible() && me.parentWindow == h && me.level == h.level);
  CHECK(inTitleBar(h, me));
  CHECK(!NSApp.active);

  [h setFrameOrigin:NSMakePoint(NSMinX(h.frame) + 80, NSMinY(h.frame) + 40)];
  CHECK(inTitleBar(h, me));  // 移动时系统当场带着走
  [h setContentSize:NSMakeSize(700, 400)];
  spin(400);
  CHECK(inTitleBar(h, me));
  pill.resize(200, 24);  // 按钮上多了“2 个在传”
  spin(400);
  CHECK(inTitleBar(h, me));

  // 调画质、重连：关掉再开一个
  for (int i = 0; i < 3; ++i) {
    SDL_DestroyWindow(w);
    spin(400);
    CHECK(!follow.present() && !pill.isVisible());
    w = stream(&h, 700 + i * 100);
    spin(600);
    CHECK(pill.isVisible() && me.parentWindow == h && inTitleBar(h, me));
  }
  follow.setActive(false);
  spin(300);
  CHECK(!pill.isVisible() && me.parentWindow == nil);
  std::cout << (failures ? "FAILED " : "PASS ") << failures << std::endl;
  return failures ? 1 : 0;
}
