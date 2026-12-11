// onedesk_host_mac.h 的实现。只用 C 接口（CoreGraphics、ApplicationServices），不用 Objective-C：
// 这个静态库要能被 Sunshine 的 CMake 直接编，不依赖它有没有开 OBJCXX。
#include "onedesk_host_mac.h"

#include <ApplicationServices/ApplicationServices.h>
#include <CoreGraphics/CoreGraphics.h>
#include <unistd.h>

namespace onedesk::host::mac {

  namespace {
    /// 能不能读到别的程序的窗口标题：没有屏幕录制权限时系统不给标题。用来兜底 CGPreflightScreenCaptureAccess——
    /// 有开发者反馈某些系统版本上授权后它要进程重启才变（实验 E9），而向导要授权一打开就打勾。
    bool can_read_other_window_titles() {
      CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID);
      if (!list) {
        return false;
      }
      bool seen = false;
      const pid_t self = getpid();
      for (CFIndex i = 0; i < CFArrayGetCount(list) && !seen; ++i) {
        auto info = static_cast<CFDictionaryRef>(CFArrayGetValueAtIndex(list, i));
        auto pid_ref = static_cast<CFNumberRef>(CFDictionaryGetValue(info, kCGWindowOwnerPID));
        int pid = 0;
        if (!pid_ref || !CFNumberGetValue(pid_ref, kCFNumberIntType, &pid) || pid == self) {
          continue;
        }
        // 菜单栏、程序坞由系统进程画，它们的窗口标题没授权也读得到，不算
        auto owner = static_cast<CFStringRef>(CFDictionaryGetValue(info, kCGWindowOwnerName));
        if (owner && (CFStringCompare(owner, CFSTR("Window Server"), 0) == kCFCompareEqualTo ||
                      CFStringCompare(owner, CFSTR("Dock"), 0) == kCFCompareEqualTo)) {
          continue;
        }
        auto name = static_cast<CFStringRef>(CFDictionaryGetValue(info, kCGWindowName));
        seen = name && CFStringGetLength(name) > 0;
      }
      CFRelease(list);
      return seen;
    }
  }  // namespace

  bool screen_recording() {
    return CGPreflightScreenCaptureAccess() || can_read_other_window_titles();
  }

  bool accessibility() {
    return AXIsProcessTrusted();
  }

  void register_in_settings() {
    if (!CGPreflightScreenCaptureAccess()) {
      CGRequestScreenCaptureAccess();
    }
    const void *keys[] = {kAXTrustedCheckOptionPrompt};
    const void *values[] = {kCFBooleanTrue};
    CFDictionaryRef opts = CFDictionaryCreate(nullptr, keys, values, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    AXIsProcessTrustedWithOptions(opts);
    CFRelease(opts);
  }

}  // namespace onedesk::host::mac
