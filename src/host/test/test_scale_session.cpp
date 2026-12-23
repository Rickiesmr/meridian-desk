// scale_session.h 的单元测试（R-044）：远程改过的缩放什么时候改回去。屏幕和磁盘都是假的，两个系统都能编。
#include <gtest/gtest.h>

#include <map>

#include "../scale_session.h"

using namespace meridiandesk::host;

namespace {

  // 规则不管这个数在系统里是什么意思，只比一样不一样。下面用 150、200 这样的数，读起来像百分比，好懂
  scale_value_t pct(int p) {
    return {.relative = p};
  }

  struct killed_t {};

  /// 假的屏幕和磁盘。log 按先后记下每个动作，看得出是不是先落盘再改。
  struct fake_t {
    std::map<std::string, int> screens;  // 不在里面 = 睡着了或拔了
    std::vector<scale_change_t> disk;
    std::vector<std::string> log;
    bool disk_ok = true;
    bool set_ok = true;
    std::size_t die_at = 0;  // 做到第几个动作（从 1 数）的时候进程没了；0 = 不死

    void act(const std::string &what) {
      if (log.size() + 1 == die_at) {
        throw killed_t {};
      }
      log.push_back(what);
    }

    scale_io_t io() {
      return {
        .read = [this](const std::string &m) -> std::optional<scale_value_t> {
          const auto it = screens.find(m);
          return it == screens.end() ? std::nullopt : std::optional(pct(it->second));
        },
        .set = [this](const std::string &m, const scale_value_t &v) {
          act("set " + m + " " + std::to_string(v.relative));
          if (set_ok) {
            screens[m] = v.relative;
          }
          return set_ok;
        },
        .save = [this](const std::vector<scale_change_t> &c) {
          act("save " + std::to_string(c.size()));
          if (disk_ok) {
            disk = c;
          }
          return disk_ok;
        },
      };
    }
  };

}  // namespace

TEST(ScaleSession, SessionEndRestoresTheOriginal) {
  fake_t f {.screens = {{"a", 150}}};
  scale_session_t s(f.io(), {});
  EXPECT_TRUE(s.change("a", pct(200)));
  EXPECT_EQ(f.screens["a"], 200);
  EXPECT_EQ(s.end(), 1);
  EXPECT_EQ(f.screens["a"], 150);
  EXPECT_TRUE(f.disk.empty());
}

TEST(ScaleSession, OriginalIsOnDiskBeforeTheScreenChanges) {
  fake_t f {.screens = {{"a", 150}}};
  scale_session_t s(f.io(), {});
  s.change("a", pct(200));
  EXPECT_EQ(f.log, (std::vector<std::string> {"save 1", "set a 200"}));
  EXPECT_EQ(f.disk, (std::vector<scale_change_t> {{"a", pct(150), pct(200)}}));
}

TEST(ScaleSession, SecondChangeInOneSessionKeepsTheFirstOriginal) {
  fake_t f {.screens = {{"a", 150}}};
  scale_session_t s(f.io(), {});
  s.change("a", pct(200));
  s.change("a", pct(250));
  s.end();
  EXPECT_EQ(f.screens["a"], 150);
}

TEST(ScaleSession, TwoDisplaysAreRestoredSeparately) {
  fake_t f {.screens = {{"a", 150}, {"b", 100}}};
  scale_session_t s(f.io(), {});
  s.change("a", pct(200));
  s.change("b", pct(125));
  EXPECT_EQ(s.end(), 2);
  EXPECT_EQ(f.screens["a"], 150);
  EXPECT_EQ(f.screens["b"], 100);
}

TEST(ScaleSession, ValueChangedAtTheDeskIsLeftAlone) {
  fake_t f {.screens = {{"a", 150}}};
  scale_session_t s(f.io(), {});
  s.change("a", pct(200));
  f.screens["a"] = 175;  // 电脑前的人自己调的
  EXPECT_EQ(s.end(), 0);
  EXPECT_EQ(f.screens["a"], 175);
  EXPECT_TRUE(f.disk.empty());
  f.screens["a"] = 200;  // 后来碰巧又调成我们改过的那档，也和我们无关了
  EXPECT_EQ(s.retry(), 0);
  EXPECT_EQ(f.screens["a"], 200);
}

TEST(ScaleSession, ValueChangedAtTheDeskBecomesTheOriginalOfTheNextChange) {
  fake_t f {.screens = {{"a", 150}}};
  scale_session_t s(f.io(), {});
  s.change("a", pct(200));
  f.screens["a"] = 175;
  s.change("a", pct(250));
  s.end();
  EXPECT_EQ(f.screens["a"], 175);
}

TEST(ScaleSession, ChangingBackToTheOriginalLeavesNothingToRestore) {
  fake_t f {.screens = {{"a", 150}}};
  scale_session_t s(f.io(), {});
  s.change("a", pct(200));
  s.change("a", pct(150));
  EXPECT_TRUE(f.disk.empty());
  f.screens["a"] = 200;  // 会话中电脑前的人自己调成 200：结束时不能替他改回 150
  EXPECT_EQ(s.end(), 0);
  EXPECT_EQ(f.screens["a"], 200);
}

TEST(ScaleSession, SameStepTouchesNothing) {
  fake_t f {.screens = {{"a", 150}}};
  scale_session_t s(f.io(), {});
  EXPECT_TRUE(s.change("a", pct(150)));
  EXPECT_TRUE(f.log.empty());
}

TEST(ScaleSession, RestoresAfterACrash) {
  fake_t f {.screens = {{"a", 200}}};
  f.disk = {{"a", pct(150), pct(200)}};
  scale_session_t s(f.io(), f.disk);
  EXPECT_TRUE(f.log.empty());  // 构造时不动屏幕
  EXPECT_EQ(s.retry(), 1);
  EXPECT_EQ(f.screens["a"], 150);
  EXPECT_TRUE(f.disk.empty());
}

// 改到一半被杀，不管死在哪一步、是第几次改。原来第二次改的时候只留新的记录，系统还没改就被杀的话，屏幕停在上一次改成的那档，
// 和记录对不上，被当成电脑前的人改过，再也不改回
TEST(ScaleSession, KilledAtAnyPointOfAnyChangeIsRestored) {
  for (const auto &picks : std::vector<std::vector<int>> {{200}, {200, 250}, {200, 250, 175}, {200, 150}}) {
    bool finished = false;
    for (std::size_t at = 1; !finished; ++at) {
      fake_t f {.screens = {{"a", 150}}, .die_at = at};
      try {
        scale_session_t s(f.io(), {});
        for (int p : picks) {
          s.change("a", pct(p));
        }
        finished = true;
      } catch (const killed_t &) {
      }
      f.die_at = 0;
      scale_session_t(f.io(), f.disk).retry();
      EXPECT_EQ(f.screens["a"], 150) << "第 " << picks.size() << " 次改，死在第 " << at << " 个动作";
      EXPECT_TRUE(f.disk.empty());
    }
  }
}

TEST(ScaleSession, AfterACrashAValueChangedAtTheDeskIsLeftAlone) {
  fake_t f {.screens = {{"a", 100}}};
  f.disk = {{"a", pct(150), pct(200)}};
  scale_session_t s(f.io(), f.disk);
  EXPECT_EQ(s.retry(), 0);
  EXPECT_EQ(f.screens["a"], 100);
  EXPECT_TRUE(f.disk.empty());
}

TEST(ScaleSession, SleepingDisplayIsRestoredWhenItComesBack) {
  fake_t f {.screens = {{"a", 150}, {"b", 100}}};
  scale_session_t s(f.io(), {});
  s.change("a", pct(200));
  s.change("b", pct(125));
  f.screens.erase("a");
  EXPECT_EQ(s.end(), 1);
  EXPECT_EQ(f.disk.size(), 1u);  // a 还欠着：这时推流进程没了，下次启动也还得上
  f.log.clear();
  EXPECT_EQ(s.retry(), 0);
  EXPECT_TRUE(f.log.empty());  // 屏幕没回来之前每次重试都不写盘
  f.screens["a"] = 200;
  EXPECT_EQ(s.retry(), 1);
  EXPECT_EQ(f.screens["a"], 150);
  EXPECT_TRUE(f.disk.empty());
}

TEST(ScaleSession, RetryDoesNothingWhileTheSessionIsOn) {
  fake_t f {.screens = {{"a", 150}}};
  scale_session_t s(f.io(), {});
  s.change("a", pct(200));
  EXPECT_EQ(s.retry(), 0);
  EXPECT_EQ(f.screens["a"], 200);
}

TEST(ScaleSession, NewSessionOnAnUnrestoredDisplayKeepsTheOldOriginal) {
  fake_t f {.screens = {{"a", 200}}};  // 上次留下的，还没来得及改回，新会话就来改了
  scale_session_t s(f.io(), {{"a", pct(150), pct(200)}});
  s.change("a", pct(250));
  EXPECT_EQ(s.retry(), 0);
  EXPECT_EQ(f.screens["a"], 250);
  s.end();
  EXPECT_EQ(f.screens["a"], 150);
}

TEST(ScaleSession, RefusesWhenTheOriginalCannotBeSaved) {
  fake_t f {.screens = {{"a", 150}}, .disk_ok = false};
  scale_session_t s(f.io(), {});
  EXPECT_FALSE(s.change("a", pct(200)));
  EXPECT_EQ(f.screens["a"], 150);
  EXPECT_EQ(s.end(), 0);
}

TEST(ScaleSession, RefusedBySystemKeepsThePreviousRecord) {
  fake_t f {.screens = {{"a", 150}}};
  scale_session_t s(f.io(), {});
  s.change("a", pct(200));
  f.set_ok = false;
  EXPECT_FALSE(s.change("a", pct(250)));
  EXPECT_EQ(f.disk, (std::vector<scale_change_t> {{"a", pct(150), pct(200)}}));
  EXPECT_EQ(s.end(), 0);  // 系统这会儿不让改
  f.set_ok = true;
  EXPECT_EQ(s.retry(), 1);
  EXPECT_EQ(f.screens["a"], 150);
}

TEST(ScaleSession, MissingDisplayCannotBeChanged) {
  fake_t f;
  scale_session_t s(f.io(), {});
  EXPECT_FALSE(s.change("a", pct(200)));
  EXPECT_TRUE(f.log.empty());
}
