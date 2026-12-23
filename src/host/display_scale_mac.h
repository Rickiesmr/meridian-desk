// Mac 显示缩放的挑档（R-044）：系统给的是一长串显示模式，这里挑出“系统设置 > 显示器”那排的几档。纯计算，单元测试在 test/test_display_scale_mac.cpp。
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "display_scale.h"

namespace meridiandesk::host::mac {

  /// 屏幕的一个显示模式。
  struct display_mode_t {
    unsigned width = 0;  ///< “看起来像”的宽（点）
    unsigned height = 0;  ///< “看起来像”的高（点）
    unsigned pixel_width = 0;  ///< 实际画多少像素；是点数的两倍时文字才清楚（Retina）
    unsigned pixel_height = 0;
    double refresh_rate = 0;  ///< 每秒刷新几次；有的内建屏幕系统给 0
    bool is_default = false;  ///< 系统标的默认模式，就是推荐的那档
  };

  /// 从全部模式里挑出能选的几档，现在用的那个总在里面。inches 是屏幕对角线的英寸数。
  /// 现在用的不是 Retina 模式，或者太小、太大、形状不同（系统设置那排不会列）时为空。
  std::optional<scale_state_t> scale_state(const std::vector<display_mode_t> &modes, const display_mode_t &current, double inches);

  /// 最近一次 set_scale 没成的原因，写日志用。只在调 set_scale 的那个线程里读。
  std::string scale_failure();

}  // namespace meridiandesk::host::mac
