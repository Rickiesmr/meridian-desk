// windowframe.h 的 Mac 实现。
#include "windowframe.h"

#import <AppKit/AppKit.h>

namespace meridiandesk::app {

  namespace {
    /// 还在的窗口才返回：串流窗口关掉以后，手里的指针就是野的
    NSWindow *alive(void *window) {
      for (NSWindow *w in NSApp.windows) {
        if ((__bridge void *) w == window) {
          return w;
        }
      }
      return nil;
    }
  }  // namespace

  QJsonObject frameOf(void *window) {
    NSWindow *w = alive(window);
    if (!w) {
      return {};
    }
    const NSRect f = w.frame;
    // Mac 的“缩放”只是换个大小，位置里已经有了，不用单独记
    return {{"x", NSMinX(f)}, {"y", NSMinY(f)}, {"w", NSWidth(f)}, {"h", NSHeight(f)}, {"max", false}};
  }

  bool applyFrame(void *window, const QJsonObject &frame) {
    NSWindow *w = alive(window);
    if (w && frame.value("w").toDouble() > 0 && !(w.styleMask & NSWindowStyleMaskFullScreen)) {
      [w setFrame:NSMakeRect(frame.value("x").toDouble(), frame.value("y").toDouble(), frame.value("w").toDouble(), frame.value("h").toDouble())
          display:NO];
    }
    return false;
  }

  void applyFrame(QWindow *window, const QJsonObject &frame) {
    if (window && !frame.isEmpty()) {
      window->create();
      applyFrame(nativeWindow(window), frame);
    }
  }

  void *nativeWindow(QWindow *window) {
    return window && window->handle() ? (__bridge void *) reinterpret_cast<NSView *>(window->winId()).window : nullptr;
  }

  void letForward(qint64 pid) {
    if (NSRunningApplication *other = [NSRunningApplication runningApplicationWithProcessIdentifier:pid_t(pid)]) {
      [NSApp yieldActivationToApplication:other];  // macOS 14 起要前台的程序先让，对方才拿得到
    }
  }

  bool inFullscreenSpace(void *window) {
    return (alive(window).styleMask & NSWindowStyleMaskFullScreen) != 0;
  }

  void comeForward() { [NSApp activate]; }

}  // namespace meridiandesk::app
