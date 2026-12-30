// R-048 的规则（virtual_display.h）：什么时候加虚拟显示器、什么时候撤。假系统，不碰真显示器。
#include "../displays_win.h"
#include "../virtual_display.h"

#include <gtest/gtest.h>

using namespace std::chrono_literals;
using namespace meridiandesk::host;

namespace {
  struct fake_t {
    bool physical = false;  // 有没有真显示器
    int back_after = -1;  // 等多少次以后真显示器自己回来，-1 表示不回来
    bool driver = true;  // 驱动能不能用
    int plugs = 0;
    int unplugs = 0;
    int pauses = 0;
    bool virt = false;
    std::function<void()> on_pause;

    virtual_display_t make() {
      return virtual_display_t({
        .no_display = [this] { return !physical && !virt; },
        .plug = [this] { ++plugs; virt = driver; return driver; },
        .unplug = [this] { ++unplugs; virt = false; },
        .pause = [this](auto) {
          if (++pauses == back_after) physical = true;
          if (on_pause) on_pause();
        },
        .log = [](const std::string &) {},
      });
    }
  };

  const auto in_session = [] { return true; };
}  // namespace

TEST(VirtualDisplay, HasDisplayNeverPlugs) {
  fake_t f {.physical = true};
  auto v = f.make();
  EXPECT_FALSE(v.ensure(in_session));
  v.end();
  EXPECT_EQ(f.plugs, 0);
  EXPECT_EQ(f.unplugs, 0);
  EXPECT_EQ(f.pauses, 0);  // 有屏幕时开流一点不变慢
}

TEST(VirtualDisplay, NoDisplayPlugsOnceAndEndRemoves) {
  fake_t f;
  auto v = f.make();
  EXPECT_TRUE(v.ensure(in_session));
  EXPECT_FALSE(v.ensure(in_session));
  EXPECT_EQ(f.plugs, 1);
  v.end();
  v.end();
  EXPECT_EQ(f.unplugs, 1);
  EXPECT_TRUE(v.ensure(in_session));  // 下次会话照样加
  EXPECT_EQ(f.plugs, 2);
}

TEST(VirtualDisplay, WaitsForRealDisplayWakingUp) {
  fake_t f {.back_after = 5};
  auto v = f.make();
  EXPECT_FALSE(v.ensure(in_session));
  EXPECT_EQ(f.plugs, 0);
}

TEST(VirtualDisplay, SessionEndedWhileWaiting) {
  fake_t f;
  bool session = true;
  f.on_pause = [&] { session = false; };
  auto v = f.make();
  EXPECT_FALSE(v.ensure([&] { return session; }));
  EXPECT_EQ(f.plugs, 0);
}

TEST(VirtualDisplay, MissingDriverTriedOncePerSession) {
  fake_t f {.driver = false};
  auto v = f.make();
  EXPECT_FALSE(v.ensure(in_session));
  EXPECT_FALSE(v.ensure(in_session));
  EXPECT_EQ(f.plugs, 1);
  v.end();
  EXPECT_EQ(f.unplugs, 0);
  v.ensure(in_session);
  EXPECT_EQ(f.plugs, 2);
}

// 照家里电脑关显示器时实测到的值（2026-12-30）：标着正在用、可用，只有设备路径是空的
TEST(VirtualDisplay, StaleActivePathIsNotADisplay) {
  DISPLAYCONFIG_PATH_INFO path {};
  path.flags = DISPLAYCONFIG_PATH_ACTIVE;
  path.targetInfo.targetAvailable = TRUE;
  path.targetInfo.statusFlags = 0x11;  // 正在用 + 系统强行保留
  EXPECT_FALSE(win::really_connected(path, L""));
  path.targetInfo.statusFlags = DISPLAYCONFIG_TARGET_IN_USE;
  EXPECT_TRUE(win::really_connected(path, L"\\\\?\\DISPLAY#X"));
  path.targetInfo.targetAvailable = FALSE;
  EXPECT_FALSE(win::really_connected(path, L"\\\\?\\DISPLAY#X"));
}
