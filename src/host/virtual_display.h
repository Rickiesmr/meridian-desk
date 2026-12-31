// 临时虚拟显示器（R-048）：被控端一块屏幕都没有时，会话期间给它加一块，会话结束撤掉。
//
// 为什么需要：显示器关掉后可能直接从系统里消失（2026-12-30 公司电脑的推流日志），没有屏幕可截，控制端只收到黑图，
// 唤醒也没用。为什么不常驻：虚拟屏幕留着，窗口会跑到看不见的那块上去。控制着的时候真显示器打开了，也因此当场撤掉。
//
// 这里只有规则，不碰系统，单元测试能直接测；加和撤由 virtual_display_win.cpp 做。
#pragma once

#include <algorithm>
#include <chrono>
#include <functional>
#include <mutex>
#include <optional>
#include <string>

namespace meridiandesk::host {

  /// 规则要用到的系统操作。
  struct virtual_display_io_t {
    std::function<bool()> no_display;  ///< 确定一块屏幕都没有时为真；查不出来（没权限、出错）算有，不乱加
    std::function<bool()> real_display;  ///< 除了自己加的那块，还有正在用的显示器时为真；查不出来算没有，不乱撤
    std::function<bool()> plug;  ///< 加一块虚拟屏幕，等到系统真的用上它才返回真
    std::function<void()> unplug;  ///< 撤掉
    std::function<void(std::chrono::milliseconds)> pause;  ///< 等一会儿
    std::function<void(const std::string &)> log;  ///< 写一行日志
  };

  /// 什么时候加、什么时候撤。各函数可以在不同线程里调。
  class virtual_display_t {
  public:
    /// io 里的函数都在调用方的线程里跑，持着锁：不要在里面再调本对象。
    explicit virtual_display_t(virtual_display_io_t io):
        io_(std::move(io)) {}

    /// 会话要画面：没有屏幕就加一块。wanted 返回假（会话已经结束）时不加。返回这次有没有加上。
    /// 真显示器刚被叫醒、别的程序正在换屏幕时会短暂一块都没有，所以连着 settle 这么久都没有才加。
    bool ensure(const std::function<bool()> &wanted) {
      std::lock_guard lock {mu_};
      if (plugged_ || failed_ || !wanted()) {
        return false;
      }
      for (auto waited = std::chrono::milliseconds {0}; waited < settle; waited += step) {
        if (!io_.no_display()) {
          return false;
        }
        io_.pause(step);
      }
      if (!io_.no_display() || !wanted()) {
        return false;
      }
      plugged_ = io_.plug();
      failed_ = !plugged_;  // 没装驱动之类的原因，再试也一样：这次会话不再试，免得每两秒卡一次
      io_.log(plugged_ ? "没有显示器，已临时加一块虚拟显示器" : "没有显示器，虚拟显示器也没加上，控制端会是黑屏");
      return plugged_;
    }

    /// 会话中隔一会儿看一次：真显示器回来了，就撤掉自己加的那块，桌面回到原来的样子。返回这次有没有撤。
    /// 显示器刚通电会时有时无，所以看着它连着在一段时间才撤。同一次会话里又关又开，要等的时间每次翻倍：
    /// 接触不良的线会一直这样，每次加、撤屏幕都要闪一下。
    bool watch(std::chrono::steady_clock::time_point now) {
      std::lock_guard lock {mu_};
      if (!plugged_ || !io_.real_display()) {
        real_since_.reset();
        return false;
      }
      if (!real_since_) {
        real_since_ = now;
      }
      if (now - *real_since_ < hold_) {
        return false;
      }
      io_.unplug();
      io_.log("显示器回来了，已撤掉虚拟显示器");
      plugged_ = false;
      real_since_.reset();
      hold_ = std::min(hold_ * 2, longest_hold);
      return true;
    }

    /// 会话真正结束：撤掉自己加的那块。
    void end() {
      std::lock_guard lock {mu_};
      if (plugged_) {
        io_.unplug();
        io_.log("会话结束，已撤掉虚拟显示器");
      }
      plugged_ = failed_ = false;
      real_since_.reset();
      hold_ = hold;
    }

    /// 连着多久没有屏幕才算真没有。
    static constexpr std::chrono::milliseconds settle {1500};
    /// 这期间多久看一次。
    static constexpr std::chrono::milliseconds step {100};
    /// 真显示器连着在多久才撤虚拟的；同一次会话里每撤一次翻倍，最长 longest_hold。
    static constexpr std::chrono::seconds hold {3};
    static constexpr std::chrono::seconds longest_hold {60};

  private:
    virtual_display_io_t io_;
    std::mutex mu_;
    bool plugged_ = false;
    bool failed_ = false;
    std::optional<std::chrono::steady_clock::time_point> real_since_;  ///< 真显示器从什么时候起一直在；不在时为空
    std::chrono::seconds hold_ = hold;  ///< 这次会话眼下要等多久
  };

}  // namespace meridiandesk::host
