// 提示条不进推流画面的 Win 实现（captureguard.h）；Mac 实现在 captureguard_mac.mm，其他平台什么也不做。
#include "captureguard.h"

#include <QDebug>

#ifdef Q_OS_WIN
#  include <windows.h>
#  ifndef WDA_EXCLUDEFROMCAPTURE
#    define WDA_EXCLUDEFROMCAPTURE 0x00000011  // 旧 SDK 头文件里没有；Win 10 2004 起系统支持
#  endif
#endif

namespace meridiandesk::app {

#ifndef Q_OS_MACOS
  bool excludeFromCapture(QWindow *window) {
#  ifdef Q_OS_WIN
    const auto hwnd = reinterpret_cast<HWND>(window->winId());
    if (SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE)) {
      return true;
    }
    qWarning() << "meridiandesk: 提示条排除出屏幕采集失败" << GetLastError();
    return false;
#  else
    Q_UNUSED(window)
    return false;
#  endif
  }
#endif

  QString captureState(QWindow *window) {
#ifdef Q_OS_WIN
    const auto hwnd = reinterpret_cast<HWND>(window->winId());
    DWORD affinity = 0;
    GetWindowDisplayAffinity(hwnd, &affinity);
    const auto ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    return QStringLiteral("采集排除=%1 鼠标穿透=%2 不抢焦点=%3")
        .arg(affinity == WDA_EXCLUDEFROMCAPTURE ? QStringLiteral("是") : QStringLiteral("否（0x%1）").arg(affinity, 0, 16))
        .arg((ex & WS_EX_TRANSPARENT) && (ex & WS_EX_LAYERED) ? QStringLiteral("是") : QStringLiteral("否"))
        .arg(ex & WS_EX_NOACTIVATE ? QStringLiteral("是") : QStringLiteral("否"));
#else
    Q_UNUSED(window)
    return {};
#endif
  }

}  // namespace meridiandesk::app
