// 提示条不进推流画面的 Mac 实现（captureguard.h）：NSWindow.sharingType = NSWindowSharingNone。
#include "captureguard.h"

#include <QDebug>

#import <AppKit/AppKit.h>

namespace meridiandesk::app {

  bool excludeFromCapture(QWindow *window) {
    // Qt 在 Mac 上的 winId 是 NSView*，它所在的 NSWindow 才有 sharingType
    NSView *view = reinterpret_cast<NSView *>(window->winId());
    NSWindow *nsWindow = view.window;
    if (nsWindow == nil) {
      qWarning() << "meridiandesk: 提示条还没有 NSWindow，没能排除出屏幕采集";
      return false;
    }
    nsWindow.sharingType = NSWindowSharingNone;
    return true;
  }

}  // namespace meridiandesk::app
