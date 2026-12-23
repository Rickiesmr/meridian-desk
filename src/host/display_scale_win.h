// Win 显示缩放的换算（R-044）：系统按“比推荐的高几档 / 低几档”说话，这里换成百分比。纯计算，单元测试在 test/test_display_scale_win.cpp。
#pragma once

#include <array>
#include <optional>
#include <string>

#include "display_scale.h"

namespace meridiandesk::host::win {

  /// 系统认得的全部档位。来自系统设置自己用的那张表（SettingsHandlers_PCDisplay.dll，build 26300，12 项）和 Wine 的一致性测试。
  inline constexpr std::array<unsigned, 12> SCALE_STEPS {100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500};

  /// DisplayConfigGetDeviceInfo 类型 -3 给的三个数，都是相对推荐那一档的格数。
  struct relative_scale_t {
    int min = 0;  ///< 最低能到哪（≤ 0）；最低总是 100%，所以推荐的一档就是表里第 -min 项
    int current = 0;  ///< 现在
    int max = 0;  ///< 最高能到哪（≥ 0），由分辨率定：缩放后至少还剩 800×600
  };

  /// 换成百分比。现值不在 [min, max] 里时为空：开着“自定义缩放”时系统给的是 1234568、1234569 这样的数。
  std::optional<scale_state_t> scale_state(const relative_scale_t &r);

  /// 要改成 percent 该填的相对格数；没有这一档时为空。
  std::optional<int> relative_step(const relative_scale_t &r, unsigned percent);

  /// 这个会话里登录的那个人（SID 的文字写法）；没人登录时为空。缩放是各人各存一份的，记“改过什么”要连人一起记。
  std::string session_user();

  /// 最近一次 set_scale 没成的原因（接口返回码等），写日志用。只在调 set_scale 的那个线程里读。
  std::string scale_failure();

}  // namespace meridiandesk::host::win
