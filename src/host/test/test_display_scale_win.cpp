// Win 显示缩放的单元测试（R-044）：换算是纯计算；读的那一半在真屏幕上只读地核对一遍，不改任何显示设置。
#include "../display_scale_win.h"
#include "../displays_win.h"  // 带着 windows.h，要排在 sddl.h 前面

#include <gtest/gtest.h>
#include <sddl.h>
#include <shellscalingapi.h>
#include <wtsapi32.h>

#include <algorithm>
#include <chrono>
#include <iostream>

using namespace meridiandesk::host;

namespace {
  std::vector<unsigned> percents(const scale_state_t &s) {
    std::vector<unsigned> out;
    for (const auto &step : s.steps) {
      out.push_back(step.percent);
    }
    return out;
  }
}  // namespace

TEST(DisplayScaleWin, FourKAsReadOnTheDevelopmentPc) {
  const auto s = win::scale_state({.min = -2, .current = 0, .max = 6});  // 28 寸 4K，2026-12-22 只读探测
  ASSERT_TRUE(s);
  EXPECT_EQ(s->current.percent, 150u);
  EXPECT_EQ(s->recommended.percent, 150u);
  EXPECT_EQ(percents(*s), (std::vector<unsigned> {100, 125, 150, 175, 200, 225, 250, 300, 350}));
}

TEST(DisplayScaleWin, CurrentAndRecommendedDiffer) {
  const auto s = win::scale_state({.min = 0, .current = 2, .max = 3});  // 1080p：推荐 100%，最高 175%
  ASSERT_TRUE(s);
  EXPECT_EQ(s->current.percent, 150u);
  EXPECT_EQ(s->recommended.percent, 100u);
  EXPECT_EQ(percents(*s), (std::vector<unsigned> {100, 125, 150, 175}));
}

TEST(DisplayScaleWin, SmallScreenHasOneStep) {
  const auto s = win::scale_state({.min = 0, .current = 0, .max = 0});  // 1280×720
  ASSERT_TRUE(s);
  EXPECT_EQ(s->steps.size(), 1u);
}

TEST(DisplayScaleWin, CustomScalingHasNoState) {
  EXPECT_FALSE(win::scale_state({.min = -2, .current = 1234568, .max = 6}));
  EXPECT_FALSE(win::scale_state({.min = -2, .current = 1234569, .max = 6}));
  EXPECT_FALSE(win::relative_step({.min = -2, .current = 1234568, .max = 6}, 200));
}

TEST(DisplayScaleWin, ValuesOutsideTheTableHaveNoState) {
  EXPECT_FALSE(win::scale_state({.min = 1, .current = 1, .max = 2}));
  EXPECT_FALSE(win::scale_state({.min = -2, .current = 0, .max = 10}));  // 150% 往上 10 档已经超过 500%
  EXPECT_FALSE(win::scale_state({.min = -20, .current = 0, .max = 0}));
}

TEST(DisplayScaleWin, PercentToRelativeStep) {
  constexpr win::relative_scale_t r {.min = -2, .current = 0, .max = 6};
  EXPECT_EQ(win::relative_step(r, 100), -2);
  EXPECT_EQ(win::relative_step(r, 150), 0);
  EXPECT_EQ(win::relative_step(r, 350), 6);
  EXPECT_FALSE(win::relative_step(r, 400));  // 系统不会拒绝，得自己拦
  EXPECT_FALSE(win::relative_step(r, 160));
  EXPECT_FALSE(win::relative_step(r, 0));
}

// 改回去为什么认格数、不认百分比：4K 上调成 200%，分辨率换成 1080p 以后系统存的数没变，读出来却是 150%
TEST(DisplayScaleWin, PercentMovesWithTheResolutionButTheStoredNumberDoesNot) {
  constexpr win::relative_scale_t at_4k {.min = -2, .current = 2, .max = 6};
  constexpr win::relative_scale_t at_1080p {.min = 0, .current = 2, .max = 3};
  EXPECT_EQ(win::scale_state(at_4k)->current.percent, 200u);
  EXPECT_EQ(win::scale_state(at_1080p)->current.percent, 150u);
}

TEST(DisplayScaleWin, EveryStepSurvivesTheRoundTrip) {
  for (int rec = 0; rec < static_cast<int>(win::SCALE_STEPS.size()); ++rec) {
    for (int cur = -rec; rec + cur < static_cast<int>(win::SCALE_STEPS.size()); ++cur) {
      const win::relative_scale_t r {.min = -rec, .current = cur, .max = static_cast<int>(win::SCALE_STEPS.size()) - 1 - rec};
      const auto s = win::scale_state(r);
      ASSERT_TRUE(s);
      EXPECT_EQ(win::relative_step(r, s->current.percent), cur);
    }
  }
}

TEST(DisplayScaleWin, UnknownDisplayReadsNothing) {
  EXPECT_FALSE(read_scale("\\\\.\\DISPLAY999"));
  EXPECT_FALSE(read_scale_value("\\\\.\\DISPLAY999"));
  EXPECT_FALSE(find_scale_value("\\\\.\\DISPLAY999", {.percent = 150}));
  EXPECT_FALSE(set_scale("\\\\.\\DISPLAY999", {}));
}

// 记录里的“是谁改的”要和这个会话里登录的人对得上：按会话的用户名查一遍编号来核对。推流进程以 SYSTEM 运行时取的是另一条路，这里验不到
TEST(DisplayScaleWin, SessionUserIsTheOneLoggedOn) {
  const auto ask = [](WTS_INFO_CLASS what) {
    LPWSTR text = nullptr;
    DWORD bytes = 0;
    WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, what, &text, &bytes);
    const std::wstring out = text ? text : L"";
    WTSFreeMemory(text);
    return out;
  };
  const auto account = ask(WTSDomainName) + L"\\" + ask(WTSUserName);
  BYTE sid[SECURITY_MAX_SID_SIZE];
  wchar_t domain[256];
  DWORD sid_size = sizeof(sid), domain_size = 256;
  SID_NAME_USE use;
  if (!LookupAccountNameW(nullptr, account.c_str(), sid, &sid_size, domain, &domain_size, &use)) {
    GTEST_SKIP() << "查不到登录的人的编号";
  }
  LPSTR text = nullptr;
  ASSERT_TRUE(ConvertSidToStringSidA(sid, &text));
  EXPECT_TRUE(win::session_user() == text);  // 不用 EXPECT_EQ：不把编号印进日志
  LocalFree(text);
}

// 对着真屏幕读一遍，和另一条公开接口（GetDpiForMonitor）比。只读。
TEST(DisplayScaleWin, ReadAgreesWithTheMonitorDpi) {
  SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  const auto sources = win::active_sources();
  if (sources.empty()) {
    GTEST_SKIP() << "没有亮着的显示器";
  }
  const auto attached = win::attached_displays();
  for (const auto &src : sources) {
    EXPECT_NE(std::find(attached.begin(), attached.end(), src.name), attached.end()) << src.name;
    EXPECT_FALSE(src.monitor.empty());
    const auto t0 = std::chrono::steady_clock::now();
    const auto s = read_scale(src.name);
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t0).count();
    ASSERT_TRUE(s) << src.name;
    EXPECT_EQ(find_scale_value(src.name, s->current), read_scale_value(src.name));

    struct find_t {
      const std::string &name;
      HMONITOR found = nullptr;
      RECT rect {};
    } find {src.name};
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR m, HDC, LPRECT, LPARAM p) -> BOOL {
      auto &f = *reinterpret_cast<find_t *>(p);
      MONITORINFOEXA info {};
      info.cbSize = sizeof(info);
      if (GetMonitorInfoA(m, &info) && f.name == info.szDevice) {
        f.found = m;
        f.rect = info.rcMonitor;
      }
      return TRUE;
    }, reinterpret_cast<LPARAM>(&find));
    ASSERT_TRUE(find.found);
    UINT dpi = 0, dpi_y = 0;
    ASSERT_EQ(GetDpiForMonitor(find.found, MDT_EFFECTIVE_DPI, &dpi, &dpi_y), S_OK);
    EXPECT_EQ(s->current.percent, dpi * 100 / 96);
    EXPECT_EQ(src.width, static_cast<uint32_t>(find.rect.right - find.rect.left));
    EXPECT_EQ(src.height, static_cast<uint32_t>(find.rect.bottom - find.rect.top));
    std::cout << src.name << (src.primary ? " primary " : " ") << src.width << "x" << src.height << " now=" << s->current.percent
              << "% recommended=" << s->recommended.percent << "% steps=" << s->steps.size() << " " << s->steps.front().percent << ".."
              << s->steps.back().percent << "% read=" << us << "us\n";
  }
}
