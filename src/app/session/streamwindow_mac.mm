// StreamWindow 的 Mac 实现（streamwindow.h，R-046）。红黄绿按钮在左边，所以小窗靠标题栏右端。
// 子窗口跟着父窗口移动、最小化；父窗口关掉时系统不会销毁子窗口，没有 Windows 那样的坑，解开就行。
#include "streamwindow.h"

#include <QGuiApplication>
#include <QScreen>

#import <AppKit/AppKit.h>

namespace meridiandesk::app {

  namespace {
    NSWindow *nativeOf(QWindow *w) {
      return w && w->handle() ? reinterpret_cast<NSView *>(w->winId()).window : nil;
    }

    constexpr int kLights = 78;  // 左边红黄绿三个按钮占的宽度

    /// 标题栏的高度；全屏时没有标题栏
    CGFloat titleHeight(NSWindow *w) {
      if ((w.styleMask & NSWindowStyleMaskFullScreen) || !(w.styleMask & NSWindowStyleMaskTitled)) {
        return 0;
      }
      return NSHeight(w.frame) - NSHeight([w contentRectForFrameRect:w.frame]);
    }

    /// Cocoa 的纵坐标从主屏幕左下往上数，Qt 从左上往下数
    qreal flip(CGFloat y) { return NSMaxY(NSScreen.screens.firstObject.frame) - y; }
  }  // namespace

  void *StreamWindow::find() const {
    for (NSWindow *w in NSApp.windows) {
      // SDL 2 里叫 SDLWindow，SDL 3（moonlight 现在用的）里叫 SDL3Window
      NSString *type = NSStringFromClass(w.class);
      if ([type hasPrefix:@"SDL"] && [type hasSuffix:@"Window"] && w.visible) {
        return (__bridge void *) w;
      }
    }
    return m_standIn && m_standIn->isVisible() ? (__bridge void *) nativeOf(m_standIn) : nullptr;
  }

  StreamWindow::Look StreamWindow::measure(void *window) const {
    NSWindow *w = (__bridge NSWindow *) window;
    Look look;
    if (w.miniaturized) {
      return look;
    }
    look.present = true;
    const NSRect f = w.frame;
    look.frame = QRect(qRound(NSMinX(f)), qRound(flip(NSMaxY(f))), qRound(NSWidth(f)), qRound(NSHeight(f)));
    look.barHeight = qRound(titleHeight(w));
    if (look.barHeight > 0) {
      share(look, look.frame.width() - kLights - 8);
    }
    return look;
  }

  void StreamWindow::place(void *window) {
    NSWindow *w = (__bridge NSWindow *) window;
    const CGFloat bar = titleHeight(w);
    for (QWindow *mine : {m_overlay.data(), m_lead.data()}) {
      NSWindow *o = nativeOf(mine);
      if (!o || !mine->isVisible()) {
        continue;
      }
      if (o.parentWindow != w) {
        [o.parentWindow removeChildWindow:o];
        [w addChildWindow:o ordered:NSWindowAbove];
        o.level = w.level;  // Qt 的工具窗口层级更高，不放下来会盖在别的程序上面
        w.appearance = [NSAppearance appearanceNamed:NSAppearanceNameAqua];  // 标题栏固定浅色，状态文字的颜色据此固定（同 Windows）
        w.titleVisibility = m_lead ? NSWindowTitleHidden : NSWindowTitleVisible;  // 标签条就是标题
      }
      const CGFloat x = mine == m_lead ? NSMinX(w.frame) + kLights : NSMaxX(w.frame) - NSWidth(o.frame) - 8;
      const NSPoint at = NSMakePoint(x, NSMaxY(w.frame) - bar + (bar - NSHeight(o.frame)) / 2);
      if (!NSEqualPoints(at, o.frame.origin)) {
        [o setFrameOrigin:at];
      }
    }
    m_host = window;
  }

  void StreamWindow::detach() {
    m_host = nullptr;
    for (QWindow *mine : {m_overlay.data(), m_lead.data()}) {
      if (NSWindow *o = nativeOf(mine); o.parentWindow) {
        [o.parentWindow removeChildWindow:o];
      }
    }
  }

}  // namespace meridiandesk::app
