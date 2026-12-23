// 读、改一块屏幕的显示缩放（R-044）。Win 实现在 display_scale_win.cpp，Mac 在 display_scale_mac.mm。
// 只管“这块屏幕现在是哪档、改成哪档”；什么时候改回去由 scale_session.h 定，两个系统共用那一份规则。
//
// 为什么同一个缩放有两种写法：scale_step_t 是给人看、给协议用的，scale_value_t 是系统自己存的那个数，改回去只认后一种。
// Win 存的是“比推荐的高几格”，推荐的一档又跟着分辨率变：4K 上调成 200%，游戏把分辨率换成 1080p，读出来就是 150%，
// 格数一直是 +2。原来按百分比比，会当成电脑前的人改过，会话前那档就再也不改回去了。
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace meridiandesk::host {

  /// 一档缩放。两个系统说法不同（Win 是百分比，Mac 是“看起来像多大”），各填各的，另一边的字段为 0（同 hostctl.DisplayScale）。
  struct scale_step_t {
    unsigned percent = 0;  ///< Win：150 表示 150%
    unsigned looks_like_width = 0;  ///< Mac：“看起来像”的宽（点）
    unsigned looks_like_height = 0;  ///< Mac：“看起来像”的高（点）
    bool operator==(const scale_step_t &) const = default;
  };

  /// 一块屏幕此刻的缩放情况。
  struct scale_state_t {
    scale_step_t current;  ///< 现在用的一档
    scale_step_t recommended;  ///< 系统推荐的一档
    std::vector<scale_step_t> steps;  ///< 能选的各档，从小到大；少于两档表示不能改
    bool operator==(const scale_state_t &) const = default;
  };

  /// 系统存着的缩放。两个系统各填各的，另一边的字段为 0。
  struct scale_value_t {
    int relative = 0;  ///< Win：比推荐的一档高几格，低的为负
    unsigned looks_like_width = 0;  ///< Mac：“看起来像”的宽（点）
    unsigned looks_like_height = 0;  ///< Mac：“看起来像”的高（点）
    bool operator==(const scale_value_t &) const = default;
  };

  /// 读一块屏幕的缩放。name 是采集用的显示器名（display_t.name：Win 是 \\.\DISPLAYn，Mac 是 CGDirectDisplayID 的十进制）。
  /// 读不出、或者用着系统的“自定义缩放”（对不上任何一档）时为空。
  std::optional<scale_state_t> read_scale(const std::string &name);

  /// 这块屏幕此刻存着的数；屏幕不在、Win 上正用着自定义缩放时为空。
  /// Mac 上现在的样子不在挑出来的那几档里也读得出（read_scale 读不出）：不然改过的屏幕认不出，就一直不改回去。
  std::optional<scale_value_t> read_scale_value(const std::string &name);

  /// 这块屏幕要改成 step 那一档该存什么数；它现在没有这一档时为空。
  std::optional<scale_value_t> find_scale_value(const std::string &name, const scale_step_t &step);

  /// 改一块屏幕的缩放。会阻塞到系统改完；返回 true 表示已经生效、读回来就是这个数。现在的分辨率容不下时不改，返回 false。
  bool set_scale(const std::string &name, const scale_value_t &value);

}  // namespace meridiandesk::host
