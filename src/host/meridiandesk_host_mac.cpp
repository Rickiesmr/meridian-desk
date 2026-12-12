// meridiandesk_host_mac.h 的实现。只用 C 接口（CoreGraphics、ApplicationServices），不用 Objective-C：
// 这个静态库要能被 Sunshine 的 CMake 直接编，不依赖它有没有开 OBJCXX。
#include "meridiandesk_host_mac.h"

#include <ApplicationServices/ApplicationServices.h>
#include <CoreGraphics/CoreGraphics.h>
#include <IOKit/pwr_mgt/IOPMLib.h>
#include <mach-o/dyld.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <climits>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

extern char **environ;

namespace meridiandesk::host::mac {

  namespace {
    /// 设了这个环境变量的推流进程只查一次两项权限就退出，退出码是 1 屏幕录制、2 辅助功能 的组合，见 fresh_permissions。
    constexpr const char *permission_check_env = "MERIDIANDESK_PERMISSION_CHECK";

    /// 在 main 之前跑：子进程模式下不启动 Sunshine，查完就走。系统库在本程序的构造函数之前已经初始化好。
    __attribute__((constructor)) void permission_check_child() {
      if (std::getenv(permission_check_env)) {
        _exit((CGPreflightScreenCaptureAccess() ? 1 : 0) | (AXIsProcessTrusted() ? 2 : 0));
      }
    }

    /// 起一个同一程序的子进程查两项权限，返回 1 屏幕录制、2 辅助功能 的组合。2026-12-12 用户真机（macOS 27）：
    /// 推流进程运行中用户打开了辅助功能开关，AXIsProcessTrusted 在这个进程里一直返回“没有”，重启推流进程才变“有”——
    /// 系统把结果缓存在进程里（屏幕录制的 CGPreflightScreenCaptureAccess 也有同样的说法，实验 E9）。新进程没有缓存，查到的就是此刻的授权。
    /// 原先屏幕录制用“能不能读到别的程序的窗口标题”兜底，同一天真机上它说“有”、Sunshine 却报没有屏幕录制权限、开流失败，已删掉。
    /// 子进程和推流进程是同一份签名的同一个程序，系统按同一个授权对象判断。起不来、等不到都当作都没有。
    int fresh_permissions() {
      char path[PATH_MAX];
      uint32_t size = sizeof(path);
      if (_NSGetExecutablePath(path, &size) != 0) {
        return 0;
      }
      std::vector<char *> env;
      for (char **e = environ; *e; ++e) {
        env.push_back(*e);
      }
      std::string flag = std::string(permission_check_env) + "=1";
      env.push_back(flag.data());
      env.push_back(nullptr);
      char *argv[] = {path, nullptr};
      pid_t pid = 0;
      if (posix_spawn(&pid, path, nullptr, nullptr, argv, env.data()) != 0) {
        return 0;
      }
      int status = 0;
      if (waitpid(pid, &status, 0) != pid) {
        return 0;  // 被 Sunshine 收子进程的处理抢先收走了：这次当作没有，2 秒后再查
      }
      return WIFEXITED(status) ? (WEXITSTATUS(status) & 3) : 0;
    }
  }  // namespace

  bool screen_recording() {
    // 本进程查到“有”就是有；查到“没有”可能是缓存，另起子进程确认（只在没授权期间每 2 秒起一次）
    return CGPreflightScreenCaptureAccess() || (fresh_permissions() & 1);
  }

  bool accessibility() {
    return AXIsProcessTrusted() || (fresh_permissions() & 2);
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

  namespace {
    uint32_t active_displays() {
      uint32_t n = 0;
      return CGGetActiveDisplayList(0, nullptr, &n) == kCGErrorSuccess ? n : 0;
    }
  }  // namespace

  void wake_display() {
    if (active_displays() > 0) {
      return;
    }
    // 用 DeclareUserActivity 而不是 PreventUserIdleDisplaySleep：后者只能拦住“将要”关屏，叫不醒已经关掉的屏幕。
    // 声明到系统自己的关屏时间后自动作废，不用记着放下；远程键鼠输入本身也算用户活动，会话里屏幕不会再关。
    IOPMAssertionID id = kIOPMNullAssertionID;
    IOPMAssertionDeclareUserActivity(CFSTR("Meridian Desk: remote session starting"), kIOPMUserActiveLocal, &id);
    using namespace std::chrono_literals;
    for (int i = 0; i < 30 && active_displays() == 0; ++i) {
      std::this_thread::sleep_for(100ms);
    }
  }

}  // namespace meridiandesk::host::mac
