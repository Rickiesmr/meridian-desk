// T-R046-1：「控制中心」按钮真的贴在串流窗口的标题栏上（src/app/session/streamwindow.h）。真的 SDL 窗口、真的 StreamWindow：
// 位置在系统按钮左边、跟着移动和缩放、全屏时让开、最小化一起收起；串流窗口销毁（调画质、重连每次都会）时小窗不能跟着没了。
// 由 streamwindow_test.py 编译，在看不见的桌面上跑；结果写进参数给的文件（在别的桌面上没有控制台）。
#define SDL_MAIN_HANDLED
#include <SDL.h>
#include <SDL_syswm.h>

#include <fstream>

#include <QAtomicInt>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QRasterWindow>

#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>

#include "session/streamwindow.h"

using namespace meridiandesk::app;

QAtomicInt g_AsyncLoggingEnabled;  // 定义在 moonlight 的 main.cpp 里，这里没链接它

namespace {
  int failures = 0;
  std::ofstream out;

  void check(bool ok, const char *what, int line) {
    out << (ok ? "ok   " : "FAIL ") << line << " " << what << std::endl;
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

  HWND native(SDL_Window *w) {
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    SDL_GetWindowWMInfo(w, &info);
    return info.info.win.window;
  }

  SDL_Window *stream(int w = 1200) {
    return SDL_CreateWindow("公司主机", 100, 100, w, 600, SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
  }

  /// 小窗在标题栏里：上下不出去，右边紧挨着系统按钮
  bool inTitleBar(HWND host, HWND pill) {
    RECT r, p, b {};
    GetWindowRect(host, &r);
    GetWindowRect(pill, &p);
    DwmGetWindowAttribute(host, DWMWA_CAPTION_BUTTON_BOUNDS, &b, sizeof b);
    POINT c {0, 0};
    ClientToScreen(host, &c);
    const int buttons = b.right > b.left ? r.left + b.left : r.right - 3 * 46 * int(GetDpiForWindow(host)) / 96;
    out << "     小窗 " << p.left << "," << p.top << " - " << p.right << "," << p.bottom << "；窗口 " << r.left << "," << r.top << " 系统按钮从 "
        << buttons << "，画面从 " << c.y << " 开始" << std::endl;
    return p.top >= r.top && p.bottom <= c.y && p.right <= buttons && buttons - p.right < 40 && p.left > r.left;
  }
}  // namespace

int main(int argc, char **argv) {
  out.open(argv[1]);
  QGuiApplication app(argc, argv);
  QGuiApplication::setQuitOnLastWindowClosed(false);
  SDL_SetMainReady();
  CHECK(SDL_Init(SDL_INIT_VIDEO) == 0);

  QRasterWindow pill;
  pill.setFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
  pill.resize(120, 24);
  StreamWindow follow;
  // 同 TitlePill.qml：present、fullscreen 决定显不显示，不比标题栏高（最大化时标题栏矮一截）
  QObject::connect(&follow, &StreamWindow::changed, &pill, [&] {
    if (follow.barHeight() > 0) {
      pill.resize(pill.width(), std::min(24, follow.barHeight()));
    }
    pill.setVisible(follow.present() && !follow.fullscreen());
  });
  follow.setOverlay(&pill);
  const HWND me = reinterpret_cast<HWND>(pill.winId());
  spin(400);
  CHECK(!pill.isVisible());

  SDL_Window *w = stream();
  HWND h = native(w);
  follow.setActive(true);
  spin(400);
  CHECK(follow.present() && !follow.fullscreen() && follow.barHeight() >= 24 && follow.room() > 300);
  CHECK(pill.isVisible() && IsWindowVisible(me));
  CHECK(GetWindow(me, GW_OWNER) == h);
  CHECK(!(GetWindowLongPtrW(me, GWL_EXSTYLE) & WS_EX_TOPMOST));  // 不盖住别的程序
  CHECK(inTitleBar(h, me));

  // 拖标题栏时 Qt 的事件循环不跑：窗口一动就要跟上，不能等
  SetWindowPos(h, nullptr, 300, 250, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
  CHECK(inTitleBar(h, me));
  SetWindowPos(h, nullptr, 0, 0, 900, 500, SWP_NOMOVE | SWP_NOZORDER);
  CHECK(inTitleBar(h, me));
  pill.resize(200, 24);  // 按钮上多了“2 个在传”
  spin(100);
  CHECK(inTitleBar(h, me));

  SDL_MaximizeWindow(w);
  spin(400);
  {
    RECT p, work;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    GetWindowRect(me, &p);
    out << "     最大化：小窗 " << p.left << "," << p.top << " - " << p.right << "," << p.bottom << "；工作区 " << work.top << " 到右 " << work.right
        << "；标题栏高 " << follow.barHeight() << std::endl;
    CHECK(inTitleBar(h, me));
    CHECK(p.top >= work.top && p.right <= work.right);  // 最大化时窗口上沿在屏幕外，小窗不能跟出去
  }
  SDL_RestoreWindow(w);
  spin(400);
  CHECK(inTitleBar(h, me));

  ShowWindow(h, SW_MINIMIZE);
  spin(400);
  CHECK(!follow.present() && !IsWindowVisible(me));
  ShowWindow(h, SW_RESTORE);
  spin(400);
  CHECK(IsWindowVisible(me) && inTitleBar(h, me));

  SDL_SetWindowFullscreen(w, SDL_WINDOW_FULLSCREEN_DESKTOP);
  spin(400);
  CHECK(follow.fullscreen() && !pill.isVisible());
  SDL_SetWindowFullscreen(w, 0);
  spin(400);
  CHECK(!follow.fullscreen() && inTitleBar(h, me));

  // 调画质、重连：关掉再开一个。小窗的窗口还得是原来那个
  for (int i = 0; i < 3; ++i) {
    SDL_DestroyWindow(w);
    CHECK(IsWindow(me));
    spin(300);
    CHECK(!follow.present() && !pill.isVisible());
    w = stream(700 + i * 200);
    h = native(w);
    spin(400);
    CHECK(pill.isVisible() && GetWindow(me, GW_OWNER) == h && inTitleBar(h, me));
  }
  // 没先隐藏就销毁的
  HWND raw = h;
  DestroyWindow(raw);
  CHECK(IsWindow(me));
  spin(300);
  CHECK(!follow.present());
  pill.show();
  spin(100);
  CHECK(IsWindowVisible(me));  // 还能用，没成僵尸

  w = stream();
  spin(400);
  follow.setActive(false);
  spin(300);
  CHECK(!pill.isVisible() && GetWindow(me, GW_OWNER) == nullptr);
  out << (failures ? "FAILED " : "PASS ") << failures << std::endl;
  out.close();
  return failures ? 1 : 0;
}
