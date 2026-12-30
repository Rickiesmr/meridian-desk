// 远程调缩放的冒烟测试用的“推流进程”（R-044）：hostctl 客户端和改回规则是真的（src/host/），屏幕是假的。由 scale_smoke.py 驱动。
//
// 屏幕是一个文本文件（环境变量 FAKE_SCREENS），一行一块：采集名 显示器编号 现在百分之几 是不是主显示器 宽 高。
// 放在文件里是为了让“推流进程被杀”以后屏幕还在，也让脚本能扮演电脑前的人去改。推荐的一档和真的一样跟着分辨率变：
// 4K 是 150%，再小的是 100%。
// 旁边的文件是给脚本用的开关：
//   streaming  正在推流：list_displays 和真的一样回 nullopt
//   busy       此刻一块屏幕都采不了（真的那边：别的地方正占着桌面复制）
//   slow       断开客户端要 1.5 秒、列一次显示器要 0.6 秒，都比改一次缩放（0.3 秒）慢
//   user       登录的是谁；没有这个文件时是 S-A
//
// 为什么不会动到真屏幕：下面这几个函数和 display_scale_win.cpp、displays_win.cpp 里的同名，静态库里的那两份就不会被链进来
// （链接器只为还没有定义的名字去库里找）。
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <thread>

#include "display_scale_win.h"
#include "displays_win.h"
#include "meridiandesk_host.h"

namespace h = meridiandesk::host;
namespace fs = std::filesystem;

namespace {
  struct screen_t {
    std::string name, monitor;
    unsigned percent = 0;
    int primary = 0;
    uint32_t width = 0, height = 0;
  };

  fs::path file() {
    return std::getenv("FAKE_SCREENS");
  }

  std::vector<screen_t> load() {
    std::vector<screen_t> out;
    std::ifstream in(file());
    for (std::string line; std::getline(in, line);) {
      screen_t s;
      if (std::istringstream(line) >> s.name >> s.monitor >> s.percent >> s.primary >> s.width >> s.height) {
        out.push_back(s);
      }
    }
    return out;
  }

  std::ostream &say() {
    return std::cout << "FAKE ";
  }

  bool on(const char *flag) {
    return fs::exists(file().parent_path() / flag);
  }

  constexpr unsigned STEPS[] {100, 125, 150, 175, 200, 250};

  unsigned recommended(const screen_t &s) {
    return s.width >= 3840 ? 150 : 100;
  }

  int position(unsigned percent) {
    return static_cast<int>(std::find(std::begin(STEPS), std::end(STEPS), percent) - std::begin(STEPS));
  }

  std::optional<screen_t> find(const std::string &name) {
    for (const auto &s : load()) {
      if (s.name == name) {
        return s;
      }
    }
    return std::nullopt;
  }
}  // namespace

namespace meridiandesk::host {
  std::optional<scale_state_t> read_scale(const std::string &name) {
    const auto s = find(name);
    if (!s) {
      return std::nullopt;
    }
    scale_state_t state {.current = {.percent = s->percent}, .recommended = {.percent = recommended(*s)}};
    for (unsigned p : STEPS) {
      state.steps.push_back({.percent = p});
    }
    return state;
  }

  std::optional<scale_value_t> find_scale_value(const std::string &name, const scale_step_t &step) {
    const auto s = find(name);
    if (!s || position(step.percent) == std::size(STEPS)) {
      return std::nullopt;
    }
    return scale_value_t {.relative = position(step.percent) - position(recommended(*s))};
  }

  std::optional<scale_value_t> read_scale_value(const std::string &name) {
    const auto s = find(name);
    return s ? find_scale_value(name, {.percent = s->percent}) : std::nullopt;
  }

  bool set_scale(const std::string &name, const scale_value_t &value) {
    const unsigned percent = STEPS[position(recommended(*find(name))) + value.relative];
    // 真的改之前原来那档必须已经在磁盘上
    const bool saved = fs::exists(fs::path(std::getenv("FAKE_DATA")) / "display-scale.json");
    say() << "set " << name << " " << percent << " saved=" << saved << std::endl;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    auto screens = load();
    std::ofstream out(file());
    for (auto &s : screens) {
      out << s.name << " " << s.monitor << " " << (s.name == name ? percent : s.percent) << " " << s.primary << " " << s.width << " " << s.height << "\n";
    }
    return true;
  }

  namespace win {
    std::string scale_failure() {
      return "";
    }

    std::string session_user() {
      std::string user = "S-A";
      std::ifstream(file().parent_path() / "user") >> user;
      return user;
    }

    std::vector<source_t> active_sources() {
      std::vector<source_t> out;
      for (const auto &s : load()) {
        out.push_back({.name = s.name, .monitor = s.monitor, .primary = s.primary != 0, .width = s.width, .height = s.height});
      }
      return out;
    }

    // 假的那几块一直在：不能让 R-048 真去加虚拟显示器
    bool any_available(const std::vector<DISPLAYCONFIG_PATH_INFO> &) {
      return true;
    }

    bool no_active_display() {
      return false;
    }

    std::vector<std::string> attached_displays() {
      std::vector<std::string> out;
      for (const auto &s : load()) {
        out.push_back(s.name);
      }
      return out;
    }
  }  // namespace win
}  // namespace meridiandesk::host

int main() {
  h::start({.kick = [](const std::string &fp) {
              say() << "kick" << std::endl;
              std::this_thread::sleep_for(std::chrono::milliseconds(on("slow") ? 1500 : 0));
              h::kicked(fp);
            },
            .list_displays = []() -> std::optional<std::vector<h::display_t>> {
              std::this_thread::sleep_for(std::chrono::milliseconds(on("slow") ? 600 : 0));
              if (on("streaming")) {
                return std::nullopt;
              }
              std::vector<h::display_t> out;
              for (const auto &s : load()) {
                if (s.name != "NOCAPTURE" && !on("busy")) {  // NOCAPTURE：接着、但采不了的那块
                  out.push_back({.name = s.name});
                }
              }
              return out;
            },
            .data_dir = std::getenv("FAKE_DATA"),
            .lost = [] { say() << "lost" << std::endl; },
            .log = [](const std::string &l) { std::cout << "LOG " << l << std::endl; }});
  std::cout << "READY" << std::endl;
  std::this_thread::sleep_for(std::chrono::minutes(3));  // 脚本用完就杀；万一脚本没了，自己也会退
  return 0;
}
