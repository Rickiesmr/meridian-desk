// 远程改过的显示缩放什么时候改回去（R-044）：会话真正结束时改回会话前那一档；电脑前的人自己又改过的话不动。
// 只有规则，不碰系统接口也不碰磁盘（由 scale_io_t 注入），两个系统共用，单元测试在 test/test_scale_session.cpp。
//
// 为什么要改回去：那一档是照控制端的屏幕挑的，坐在电脑前的人用着不合适（协议注释 hostctl.proto SetDisplayScale 的约定）。
// 为什么要先落盘再改：Win 改了就一直有效，推流进程被杀、断电以后没人记得原来是哪档。Mac 用的是“进程没了自动还原”的改法，不用落盘。
#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "display_scale.h"

namespace meridiandesk::host {

  /// 一块被我们改过缩放、还没改回去的屏幕。
  struct scale_change_t {
    std::string monitor;  ///< 认屏幕用的编号，重启后不变（Win 的 \\.\DISPLAYn 会变，不能用），还带着是谁登录时改的
    scale_value_t original;  ///< 会话开始前那一档，要改回的就是它
    scale_value_t ours;  ///< 我们改成的那一档；现值不是它，就说明电脑前的人改过
    bool operator==(const scale_change_t &) const = default;
  };

  /// 规则要用到的外部动作。
  struct scale_io_t {
    /// 那块屏幕现在是哪一档；屏幕不在（拔了、睡着了）、换了人登录、读不出时为空。
    std::function<std::optional<scale_value_t>(const std::string &monitor)> read;
    /// 改成某一档，系统已经生效才返回 true。
    std::function<bool(const std::string &monitor, const scale_value_t &value)> set;
    /// 把还没改回去的屏幕记到磁盘（空表示没有了）；返回 false 表示没记下。
    std::function<bool(const std::vector<scale_change_t> &changes)> save;
  };

  /// 记着改过哪些屏幕、到时候改回去。不加锁：只在改缩放的那个线程里用。
  class scale_session_t {
  public:
    /// left_over 是上次没来得及改回去的（推流进程被杀、断电），从磁盘读来。构造时不动屏幕，调 retry() 才改。
    scale_session_t(scale_io_t io, std::vector<scale_change_t> left_over);

    /// 会话中改一块屏幕。返回 true 表示已经是这一档。记不下来就不改：改了却不知道原来是哪档，比改不了更糟。
    bool change(const std::string &monitor, const scale_value_t &value);

    /// 会话真正结束：改过的屏幕都改回去。此刻够不着的（睡着了、拔了）留给 retry()。返回改回了几块。
    int end();

    /// 再试一次该改回、上次没改成的屏幕。返回改回了几块。
    int retry();

  private:
    // 要不要改回只在内存里记：落到磁盘上的，下次启动时一律都该改回
    struct entry_t {
      scale_change_t change;
      bool due;  // 该改回了：会话已经结束，或是上次运行留下的
    };

    // 换上新的记录并落盘；没落盘就不换：内存和磁盘说法不一，崩溃后就会改错
    bool store(std::vector<entry_t> next);

    scale_io_t io_;
    std::vector<entry_t> entries_;
  };

}  // namespace meridiandesk::host
