// 把一个窗口的位置原样交给另一个进程的窗口（specs/006 R-602：换标签时窗口像没动过），以及让别的进程的窗口能到前台来。
// 都用系统的原始坐标（Win 物理像素、Mac 屏幕点），不经 Qt 换算：两块屏缩放不同时，逻辑坐标来回换算会差几个像素。
#pragma once

#include <QJsonObject>
#include <QWindow>

namespace meridiandesk::app {

  /// 窗口（HWND / NSWindow*）的位置：{ x, y, w, h, max }；max 是最大化着，这时 x、y、w、h 是还原后的。窗口已经没了时为空
  QJsonObject frameOf(void *window);
  /// 把窗口摆到那个位置（不管最大化）；frame 为空时不动。不会让藏着的窗口露出来。返回它该不该最大化：由窗口的主人（SDL、Qt）去做，它们才记得住
  bool applyFrame(void *window, const QJsonObject &frame);
  /// 同 applyFrame，摆 Qt 自己的窗口，要最大化的也最大化
  void applyFrame(QWindow *window, const QJsonObject &frame);
  /// Qt 窗口对应的系统窗口；还没建出来时为空
  void *nativeWindow(QWindow *window);
  /// 允许进程 pid 把自己的窗口拿到前台；只有现在在前台的程序说了才算，所以在请对方出来之前调。0 = 谁都行（只有 Win 认）
  void letForward(qint64 pid);

#ifdef Q_OS_MACOS
  /// 窗口在单独的全屏空间里：藏起来会退出全屏（R-602）
  bool inFullscreenSpace(void *window);
  /// 让本程序到前台来
  void comeForward();
#endif

}  // namespace meridiandesk::app
