// StreamWindow 两个系统共用的部分和 Windows 的实现（streamwindow.h，R-046）；Mac 的在 streamwindow_mac.mm。
#include "streamwindow.h"

#include <QGuiApplication>
#include <QScreen>

#ifdef Q_OS_WIN
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
  // commctrl.h 和 dwmapi.h 要在 windows.h 后面
  #include <commctrl.h>
  #include <dwmapi.h>
#endif

namespace meridiandesk::app {

  StreamWindow::StreamWindow(QObject *parent):
      QObject(parent) {
    m_poll.setInterval(250);
    connect(&m_poll, &QTimer::timeout, this, &StreamWindow::update);
  }

  StreamWindow::~StreamWindow() {
    detach();
  }

  void StreamWindow::setOverlay(QWindow *w) {
    if (w == m_overlay) {
      return;
    }
    detach();
    m_overlay = w;
    if (w) {
      connect(w, &QWindow::widthChanged, this, &StreamWindow::update);
      connect(w, &QWindow::visibleChanged, this, &StreamWindow::update);
    }
    emit changed();
    update();
  }

  void StreamWindow::setStandIn(QWindow *w) {
    if (w != m_standIn) {
      m_standIn = w;
      emit changed();
    }
  }

  void StreamWindow::setActive(bool on) {
    if (on == m_active) {
      return;
    }
    m_active = on;
    on ? m_poll.start() : m_poll.stop();
    emit changed();
    update();
  }

  void StreamWindow::update() {
    void *window = m_active ? find() : nullptr;
    if (m_host && window != m_host) {
      detach();
    }
    const Look look = window ? measure(window) : Look();
    if (!look.same(m_now)) {
      m_now = look;
      emit changed();  // 小窗据此显示、改宽度，所以摆位置放在后面
    }
    if (window && look.present && m_overlay && m_overlay->isVisible() && look.barHeight > 0) {
      place(window);
    }
  }

#ifdef Q_OS_WIN

  namespace {
    StreamWindow *following = nullptr;  // 一个进程只有一个串流窗口；CBT 钩子没有地方带参数
    HHOOK cbt = nullptr;

    /// 串流窗口动了、隐藏了：马上跟上，不等定时。拖标题栏时系统自己转消息循环，Qt 的定时器和事件都不跑，只有这里跑得到
    LRESULT CALLBACK watch(HWND h, UINT msg, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR self) {
      auto *me = reinterpret_cast<StreamWindow *>(self);
      if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(h, watch, id);
        return DefSubclassProc(h, msg, w, l);
      }
      const LRESULT r = DefSubclassProc(h, msg, w, l);
      if (msg == WM_WINDOWPOSCHANGED) {
        // SDL 销毁窗口前先隐藏它（SDL_DestroyWindow → SDL_HideWindow），这时就解开，附属的小窗不会跟着被销毁
        if (reinterpret_cast<const WINDOWPOS *>(l)->flags & SWP_HIDEWINDOW) {
          me->detach();
        }
        me->update();
      }
      return r;
    }

    /// 再保一道：没先隐藏就直接销毁的，在系统动手之前解开（这个通知早于附属窗口被销毁）
    LRESULT CALLBACK beforeDestroy(int code, WPARAM w, LPARAM l) {
      if (code == HCBT_DESTROYWND && following && following->overlay()) {
        const HWND overlay = reinterpret_cast<HWND>(following->overlay()->winId());
        if (GetWindow(overlay, GW_OWNER) == reinterpret_cast<HWND>(w)) {
          following->detach();
        }
      }
      return CallNextHookEx(nullptr, code, w, l);
    }

    qreal scaleOf(HWND h) { return GetDpiForWindow(h) / 96.0; }

    /// 标题栏固定白底（用户 2026-12-27：“上面我要白色的背景”），系统设了深色也是，上面的状态文字颜色据此固定。
    /// Win11 能直接定颜色；Win10 只有深色模式这个开关
    void whiteCaption(HWND h) {
      const BOOL dark = FALSE;
      DwmSetWindowAttribute(h, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
      const COLORREF back = RGB(0xFF, 0xFF, 0xFF), text = RGB(0x1D, 0x1D, 0x1F);  // tokens streamTitle、streamTitleText
      DwmSetWindowAttribute(h, 35 /* DWMWA_CAPTION_COLOR */, &back, sizeof back);
      DwmSetWindowAttribute(h, 36 /* DWMWA_TEXT_COLOR */, &text, sizeof text);
    }

    /// 系统按钮（最小化、最大化、关闭）左边在屏幕上的横坐标，物理像素
    int buttonsLeft(HWND h, const RECT &window) {
      RECT b {};
      if (SUCCEEDED(DwmGetWindowAttribute(h, DWMWA_CAPTION_BUTTON_BOUNDS, &b, sizeof b)) && b.right > b.left) {
        return window.left + b.left;
      }
      return window.right - int(3 * 46 * scaleOf(h));  // 问不到时按标准宽度算：每个 46
    }
  }  // namespace

  void *StreamWindow::find() const {
    HWND found = nullptr;
    EnumThreadWindows(  // moonlight 在主线程建窗口
      GetCurrentThreadId(),
      [](HWND h, LPARAM p) -> BOOL {
        wchar_t cls[32] = {};
        GetClassNameW(h, cls, 32);
        if (wcscmp(cls, L"SDL_app") == 0 && IsWindowVisible(h)) {
          *reinterpret_cast<HWND *>(p) = h;
          return FALSE;
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&found));
    if (!found && m_standIn && m_standIn->isVisible()) {
      found = reinterpret_cast<HWND>(m_standIn->winId());
    }
    return found;
  }

  StreamWindow::Look StreamWindow::measure(void *window) const {
    const auto h = static_cast<HWND>(window);
    Look look;
    RECT r;
    if (IsIconic(h) || !GetWindowRect(h, &r)) {
      return look;
    }
    look.present = true;
    const qreal dpr = scaleOf(h);
    // Win 上 Qt 的屏幕左上角就是物理坐标，屏内按缩放比折成逻辑坐标
    const QPoint mid((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    for (const QScreen *s : QGuiApplication::screens()) {
      const QRect g = s->geometry();
      if (QRect(g.topLeft(), g.size() * s->devicePixelRatio()).contains(mid)) {
        const qreal k = s->devicePixelRatio();
        look.frame = QRect(g.x() + qRound((r.left - g.x()) / k), g.y() + qRound((r.top - g.y()) / k),
                           qRound((r.right - r.left) / k), qRound((r.bottom - r.top) / k));
      }
    }
    if ((GetWindowLongPtrW(h, GWL_STYLE) & WS_CAPTION) != WS_CAPTION) {
      return look;  // 全屏：没有标题栏
    }
    RECT seen = r;  // 看得见的边：最大化时窗口上沿在屏幕外面
    DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &seen, sizeof seen);
    MONITORINFO mi {sizeof mi};
    GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi);
    POINT client {0, 0};
    ClientToScreen(h, &client);
    look.barHeight = int((client.y - std::max<LONG>(seen.top, IsZoomed(h) ? mi.rcWork.top : seen.top)) / dpr);  // 往下取整：放进去的东西不能高出去一像素
    // 左边留 160：窗口图标、几个字的标题，和能按住拖动的空白
    look.room = std::max(0, qRound((buttonsLeft(h, r) - r.left) / dpr) - 160);
    return look;
  }

  void StreamWindow::place(void *window) {
    const auto h = static_cast<HWND>(window), o = reinterpret_cast<HWND>(m_overlay->winId());
    if (m_host != window) {
      m_host = window;
      following = this;
      SetWindowSubclass(h, watch, 1, reinterpret_cast<DWORD_PTR>(this));
      if (!cbt) {
        cbt = SetWindowsHookExW(WH_CBT, beforeDestroy, nullptr, GetCurrentThreadId());
      }
      whiteCaption(h);
    }
    if (GetWindow(o, GW_OWNER) != h) {  // Qt 每次显示窗口都会按 transientParent 重设，所以每次都看
      SetWindowLongPtrW(o, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(h));
    }
    RECT r, me, seen;
    GetWindowRect(h, &r);
    GetWindowRect(o, &me);
    seen = r;
    DwmGetWindowAttribute(h, DWMWA_EXTENDED_FRAME_BOUNDS, &seen, sizeof seen);
    POINT client {0, 0};
    ClientToScreen(h, &client);
    // 直接按物理像素摆，不经 QML 的 x、y：窗口横跨两块缩放不同的屏幕时，逻辑坐标换算会差出去
    const int bar = int(m_now.barHeight * scaleOf(h)), gap = int(8 * scaleOf(h));
    const int x = buttonsLeft(h, r) - (me.right - me.left) - gap, y = client.y - bar + std::max(0, (bar - int(me.bottom - me.top)) / 2);
    if (x != me.left || y != me.top) {
      SetWindowPos(o, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
  }

  void StreamWindow::detach() {
    if (m_host) {
      RemoveWindowSubclass(static_cast<HWND>(m_host), watch, 1);
      m_host = nullptr;
    }
    if (cbt && following == this) {
      UnhookWindowsHookEx(cbt);
      cbt = nullptr;
      following = nullptr;
    }
    if (m_overlay && m_overlay->handle()) {
      SetWindowLongPtrW(reinterpret_cast<HWND>(m_overlay->winId()), GWLP_HWNDPARENT, 0);
    }
  }

#elif !defined(Q_OS_MACOS)

  void *StreamWindow::find() const { return nullptr; }

  StreamWindow::Look StreamWindow::measure(void *) const { return {}; }

  void StreamWindow::place(void *) {}

  void StreamWindow::detach() { m_host = nullptr; }

#endif

}  // namespace meridiandesk::app
