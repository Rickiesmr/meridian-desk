// Mac 显示缩放的单元测试（R-044）：挑档是纯计算，用真机和公开资料里的模式表核对；读的那一半在真屏幕上只读地看一遍，不改任何显示设置。
// 只能在 Mac 上编（没有接进 test/CMakeLists.txt，那份给 Windows 用）。在仓库根目录，gtest 用 Sunshine 带的：
//   G=upstream/sunshine/third-party/lizardbyte-common/third-party/googletest/googletest
//   c++ -std=c++20 -I$G/include -I$G src/host/test/test_display_scale_mac.cpp src/host/display_scale_mac.mm $G/src/gtest-all.cc $G/src/gtest_main.cc
//     -framework CoreGraphics -framework CoreFoundation -o /tmp/test_display_scale_mac && /tmp/test_display_scale_mac
#include "../display_scale_mac.h"

#include <CoreGraphics/CoreGraphics.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

using namespace meridiandesk::host;
using mac::display_mode_t;

namespace {
  display_mode_t retina(unsigned width, unsigned height, double refresh_rate = 60) {
    return {.width = width, .height = height, .pixel_width = width * 2, .pixel_height = height * 2, .refresh_rate = refresh_rate};
  }

  display_mode_t plain(unsigned width, unsigned height) {
    return {.width = width, .height = height, .pixel_width = width, .pixel_height = height, .refresh_rate = 60};
  }

  display_mode_t recommended(display_mode_t mode) {
    mode.is_default = true;
    return mode;
  }

  std::string sizes(const std::optional<scale_state_t> &s) {
    std::string out;
    for (const auto &step : s ? s->steps : std::vector<scale_step_t> {}) {
      out += (out.empty() ? "" : " ") + std::to_string(step.looks_like_width) + "x" + std::to_string(step.looks_like_height);
    }
    return out;
  }

  // 用户的 13 寸 M1（MacBookPro17,1，macOS 27.2.1），2026-12-22 读到的全部 8 个模式；屏幕 287×179 毫米
  const std::vector<display_mode_t> M1 {
    retina(960, 600), retina(1024, 640), retina(1280, 800), recommended(retina(1440, 900)), retina(1680, 1050),
    plain(1920, 1200), plain(2048, 1280), plain(2560, 1600),
  };
  constexpr double M1_INCHES = 13.3;

  // 27 寸 4K 显示器常见的模式表（没有真机，按公开资料拼的）
  const std::vector<display_mode_t> FOUR_K {
    retina(1280, 720), retina(1504, 846), retina(1600, 900), recommended(retina(1920, 1080)), retina(2048, 1152),
    retina(2304, 1296), retina(2560, 1440), retina(3008, 1692), retina(3200, 1800), plain(3840, 2160), plain(1920, 1080),
  };
}  // namespace

// 和这台 Mac 的“系统设置 > 显示器”里那排一样
TEST(DisplayScaleMac, SameStepsAsSystemSettingsOnTheM1) {
  const auto s = mac::scale_state(M1, M1[3], M1_INCHES);
  EXPECT_EQ(sizes(s), "1024x640 1280x800 1440x900 1680x1050");
  ASSERT_TRUE(s);
  EXPECT_EQ(s->current, (scale_step_t {.looks_like_width = 1440, .looks_like_height = 900}));
  EXPECT_EQ(s->recommended, s->current);
}

TEST(DisplayScaleMac, StepsDoNotDependOnTheCurrentOne) {
  const auto s = mac::scale_state(M1, M1[1], M1_INCHES);
  EXPECT_EQ(sizes(s), "1024x640 1280x800 1440x900 1680x1050");
  ASSERT_TRUE(s);
  EXPECT_EQ(s->current.looks_like_width, 1024u);
  EXPECT_EQ(s->recommended.looks_like_width, 1440u);
}

// 刘海屏 14 寸：用户在 macrumors 上贴的五档；同时列着的 16:10 尺寸（刘海两边留黑）不算
TEST(DisplayScaleMac, FourteenInchWithNotch) {
  const std::vector<display_mode_t> modes {
    retina(1024, 640, 120), retina(1024, 665, 120), retina(1147, 745, 120), retina(1352, 878, 120), recommended(retina(1512, 982, 120)),
    retina(1512, 945, 120), retina(1800, 1169, 120), retina(1512, 982, 60), retina(1800, 1169, 60),
  };
  EXPECT_EQ(sizes(mac::scale_state(modes, modes[4], 14.2)), "1024x665 1147x745 1352x878 1512x982 1800x1169");
}

TEST(DisplayScaleMac, BigMonitorIsThinnedToFive) {
  EXPECT_EQ(sizes(mac::scale_state(FOUR_K, FOUR_K[3], 27)), "1280x720 1504x846 1920x1080 2560x1440 3008x1692");
}

// 24 寸 4K 从 1296 起步，往小字那头就有三档：大字那头也要留得下
TEST(DisplayScaleMac, BothEndsSurviveTheLimit) {
  EXPECT_EQ(sizes(mac::scale_state(FOUR_K, FOUR_K[3], 24)), "1504x846 1920x1080 2304x1296 2560x1440 3008x1692");
}

// 大显示器上相邻的模式挤在一段里：现在用的那个总要在，不然整块屏幕都不能改
TEST(DisplayScaleMac, CurrentStepIsAlwaysOffered) {
  for (const auto &m : FOUR_K) {
    if (m.pixel_width == m.width * 2) {
      const auto s = mac::scale_state(FOUR_K, m, 27);
      ASSERT_TRUE(s) << m.width;
      EXPECT_LE(s->steps.size(), 5u) << m.width;
    }
  }
}

// 选了哪一档，那一档下次都还得在：原来照着现在用的那个挑，25 寸 4K 从 1440 选 720，整排跟着变，720 反而不在里面，
// 读不出现在是哪一档，缩放那一栏没了，会话结束也改不回去
TEST(DisplayScaleMac, EveryOfferedStepIsStillOfferedAfterPickingIt) {
  for (double inches = 20; inches <= 43; inches += 0.5) {
    for (const auto &from : FOUR_K) {
      const auto s = mac::scale_state(FOUR_K, from, inches);
      for (const auto &step : s ? s->steps : std::vector<scale_step_t> {}) {
        const auto after = mac::scale_state(FOUR_K, retina(step.looks_like_width, step.looks_like_height), inches);
        ASSERT_TRUE(after) << inches << " 寸，从 " << from.width << " 选 " << step.looks_like_width;
        EXPECT_EQ(after->current, step);
        // 默认的那档也总要在，不然选过别的就回不去了：22 寸 4K 从默认的 1080 选 1440，1080 会被 1152 挤掉
        EXPECT_LE(after->steps.size(), 5u);
        if (from.is_default) {
          EXPECT_NE(std::find(after->steps.begin(), after->steps.end(), after->recommended), after->steps.end())
            << inches << " 寸，选了 " << step.looks_like_width << "：" << sizes(after);
        }
      }
    }
  }
}

// 在“显示所有分辨率”里挑了不在这排里的：对不上任何一档，不给改（同 Win 的自定义缩放）
TEST(DisplayScaleMac, OtherResolutionsHaveNoState) {
  EXPECT_FALSE(mac::scale_state(M1, M1[0], M1_INCHES));  // 960x600
  EXPECT_FALSE(mac::scale_state(M1, M1[7], M1_INCHES));  // 2560x1600 低分辨率
  EXPECT_FALSE(mac::scale_state(FOUR_K, FOUR_K[10], 27));  // 1920x1080 低分辨率：同样大小的 Retina 模式在这排里，也不能当成它
}

// 只有 1 倍模式的显示器没有“更大字体”可选
TEST(DisplayScaleMac, MonitorWithoutRetinaModesHasNoState) {
  const std::vector<display_mode_t> modes {plain(1280, 720), recommended(plain(1920, 1080))};
  EXPECT_FALSE(mac::scale_state(modes, modes[1], 24));
}

// 竖着放的屏幕：短边不到 640 的才去掉
TEST(DisplayScaleMac, RotatedScreen) {
  std::vector<display_mode_t> modes = M1;
  for (auto &m : modes) {
    std::swap(m.width, m.height);
    std::swap(m.pixel_width, m.pixel_height);
  }
  EXPECT_EQ(sizes(mac::scale_state(modes, modes[3], M1_INCHES)), "640x1024 800x1280 900x1440 1050x1680");
}

// 这台 Mac 的主屏幕，只读
TEST(DisplayScaleMac, ReadsTheRealScreen) {
  const auto id = CGMainDisplayID();
  if (!id) {
    GTEST_SKIP() << "no display";
  }
  const auto s = read_scale(std::to_string(id));
  ASSERT_TRUE(s);
  std::cout << "main display: " << sizes(s) << ", now " << s->current.looks_like_width << ", recommended " << s->recommended.looks_like_width << "\n";
  EXPECT_EQ(s->current.looks_like_width, CGDisplayBounds(id).size.width);
  EXPECT_EQ(read_scale_value(std::to_string(id)), find_scale_value(std::to_string(id), s->current));
  EXPECT_NE(std::find(s->steps.begin(), s->steps.end(), s->current), s->steps.end());
}

// 编号 0 在系统接口里等于主屏幕，不能认；拔掉的屏幕、旧编号读不出也改不了
TEST(DisplayScaleMac, RefusesNamesThatAreNotAScreen) {
  for (const char *name : {"", "0", "1234", "1x", "-1", "\\\\.\\DISPLAY1"}) {
    EXPECT_FALSE(read_scale(name)) << name;
    EXPECT_FALSE(read_scale_value(name)) << name;
    EXPECT_FALSE(set_scale(name, {.looks_like_width = 1440, .looks_like_height = 900})) << name;
  }
}
