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

// 公司电脑 2026-12-30 的样子：显示器都没了，Windows 还留着一条标成“正在用”的旧通路
TEST(VirtualDisplay, StaleActivePathIsNotADisplay) {
  DISPLAYCONFIG_PATH_INFO stale {};
  stale.flags = DISPLAYCONFIG_PATH_ACTIVE;
  stale.targetInfo.targetAvailable = FALSE;
  EXPECT_FALSE(win::any_available({}));
  EXPECT_FALSE(win::any_available({stale}));
  auto real = stale;
  real.targetInfo.targetAvailable = TRUE;
  EXPECT_TRUE(win::any_available({stale, real}));
}
