// macapp.h 的实现：切换 NSApplication 的激活策略。
#include "macapp.h"

#import <AppKit/AppKit.h>

namespace meridiandesk::app {

  void showInDock() {
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp activate];  // 用户刚点了图标，主界面要到前面；macOS 14 起的写法（最低系统 14.4，tools/build/package_mac.sh）
  }

}  // namespace meridiandesk::app
