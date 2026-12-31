// windowframe.h 的 Windows 实现；Mac 的在 windowframe_mac.mm。
#include "windowframe.h"

#ifdef Q_OS_WIN
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#endif

namespace meridiandesk::app {

#ifndef Q_OS_MACOS

  QJsonObject frameOf(void *window) {
  #ifdef Q_OS_WIN
    const auto h = static_cast<HWND>(window);
    WINDOWPLACEMENT p {sizeof p};
    if (!h || !IsWindow(h) || !GetWindowPlacement(h, &p)) {
      return {};
    }
    // 最小化着的也算“还原后会最大化”（WPF_RESTORETOMAXIMIZED）
    const bool max = p.showCmd == SW_SHOWMAXIMIZED || (p.showCmd == SW_SHOWMINIMIZED && (p.flags & WPF_RESTORETOMAXIMIZED));
    RECT r = p.rcNormalPosition;
    if (!max && p.showCmd != SW_SHOWMINIMIZED) {
      GetWindowRect(h, &r);  // 贴靠在半边屏幕时 rcNormalPosition 是贴靠前的
    }
    return {{"x", int(r.left)}, {"y", int(r.top)}, {"w", int(r.right - r.left)}, {"h", int(r.bottom - r.top)}, {"max", max}};
  #else
    Q_UNUSED(window);
    return {};
  #endif
  }

  bool applyFrame(void *window, const QJsonObject &frame) {
  #ifdef Q_OS_WIN
    const auto h = static_cast<HWND>(window);
    if (!h || !IsWindow(h) || frame.value("w").toInt() <= 0) {
      return false;
    }
    const int x = frame.value("x").toInt(), y = frame.value("y").toInt(), w = frame.value("w").toInt(), t = frame.value("h").toInt();
    if (!IsZoomed(h)) {
      // 换到缩放不同的屏幕时，窗口自己会按新的缩放再改一次大小，所以摆两遍
      for (int i = 0; i < 2; ++i) {
        SetWindowPos(h, nullptr, x, y, w, t, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
      }
    }
    return frame.value("max").toBool();
  #else
    Q_UNUSED(window);
    Q_UNUSED(frame);
    return false;
  #endif
  }

  void applyFrame(QWindow *window, const QJsonObject &frame) {
    if (!window || frame.isEmpty()) {
      return;
    }
    window->create();
    if (!frame.value("max").toBool()) {
      window->setWindowStates(Qt::WindowNoState);  // 先还原：最大化着的摆不动
    }
    if (applyFrame(nativeWindow(window), frame)) {
      window->setWindowStates(Qt::WindowMaximized);
    }
  }

  void *nativeWindow(QWindow *window) {
    return window && window->handle() ? reinterpret_cast<void *>(window->winId()) : nullptr;
  }

  void letForward(qint64 pid) {
  #ifdef Q_OS_WIN
    AllowSetForegroundWindow(pid > 0 ? DWORD(pid) : ASFW_ANY);
  #else
    Q_UNUSED(pid);
  #endif
  }

#endif

}  // namespace meridiandesk::app
