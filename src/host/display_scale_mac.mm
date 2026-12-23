// display_scale.h 的 Mac 实现：只用公开的 CoreGraphics。改缩放就是换一个显示模式（点数变，画的像素总是点数的两倍）。
//
// 改法用 kCGConfigureForAppOnly：只在本进程活着时有效，推流进程被杀、崩溃时系统自己换回用户原来的设置，所以 Mac 不用像 Win 那样先落盘。
// 放弃的：kCGConfigureForSession 要注销才还原，kCGConfigurePermanently 会改掉用户自己的设置。
// 挑档的规则照着系统设置自己用的（MonitorPanel.framework 的 bucketizeDisplayModes，2026-12-22 在用户 M1 上读出来的，记录在
// specs/001-一体化远控/evidence/smooth-scale-1222/scale-mac.md）；那个框架不公开，不直接调它。
#include "display_scale_mac.h"

#include <CoreGraphics/CoreGraphics.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <memory>
#include <thread>
#include <type_traits>

namespace meridiandesk::host {

  namespace mac {

    namespace {
      constexpr double MIN_SHORT_SIDE = 640;  // 系统设置的下限：再小很多窗口放不下
      constexpr double COMFORTABLE_PPI = 110;  // 系统设置从“每英寸 110 点”那一档开始往两边挑
      constexpr double MAX_PPI = 180;  // 每英寸 180 点以上字太小，系统设置不列
      constexpr std::size_t MAX_STEPS = 5;
      constexpr std::uint32_t DEFAULT_MODE = 0x4;  // IOGraphicsTypes.h 的 kDisplayModeDefaultFlag
      constexpr auto CHANGE_TIMEOUT = std::chrono::seconds(3);

      std::string failure;  // 见 scale_failure

      struct release_t {
        void operator()(CGDisplayModeRef mode) const {
          CGDisplayModeRelease(mode);
        }

        void operator()(CFArrayRef list) const {
          CFRelease(list);
        }
      };

      template<class T>
      using owned_t = std::unique_ptr<std::remove_pointer_t<T>, release_t>;

      /// Retina 而且刷新率和现在一样：换缩放不该顺带把 120 赫兹换成 60。差半赫兹以内算一样（59.94 和 60）。
      bool same_kind(const display_mode_t &mode, const display_mode_t &current) {
        return mode.pixel_width == mode.width * 2 && std::abs(mode.refresh_rate - current.refresh_rate) < 0.5;
      }

      scale_step_t to_step(const display_mode_t &mode) {
        return {.looks_like_width = mode.width, .looks_like_height = mode.height};
      }

      scale_value_t to_value(const display_mode_t &mode) {
        return {.looks_like_width = mode.width, .looks_like_height = mode.height};
      }

      display_mode_t describe(CGDisplayModeRef mode) {
        return {
          .width = static_cast<unsigned>(CGDisplayModeGetWidth(mode)),
          .height = static_cast<unsigned>(CGDisplayModeGetHeight(mode)),
          .pixel_width = static_cast<unsigned>(CGDisplayModeGetPixelWidth(mode)),
          .pixel_height = static_cast<unsigned>(CGDisplayModeGetPixelHeight(mode)),
          .refresh_rate = CGDisplayModeGetRefreshRate(mode),
          .is_default = (CGDisplayModeGetIOFlags(mode) & DEFAULT_MODE) != 0,
        };
      }

      /// 屏幕编号；不是编号时为空。0 不认：系统接口把它当主屏幕。
      std::optional<CGDirectDisplayID> parse_id(const std::string &name) {
        CGDirectDisplayID id = 0;
        const auto [end, error] = std::from_chars(name.data(), name.data() + name.size(), id);
        if (error != std::errc {} || end != name.data() + name.size() || id == 0) {
          return std::nullopt;
        }
        return id;
      }

      /// 屏幕现在的模式；屏幕不在了为空。
      owned_t<CGDisplayModeRef> current_mode(CGDirectDisplayID id) {
        return owned_t<CGDisplayModeRef>(CGDisplayCopyDisplayMode(id));
      }

      /// 屏幕能用的全部模式。不带这个选项时系统不列 Retina 模式，连正在用的那个都没有。
      owned_t<CFArrayRef> all_modes(CGDirectDisplayID id) {
        const void *key = kCGDisplayShowDuplicateLowResolutionModes;
        const void *value = kCFBooleanTrue;
        const auto options = CFDictionaryCreate(kCFAllocatorDefault, &key, &value, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
        owned_t<CFArrayRef> modes(CGDisplayCopyAllDisplayModes(id, options));
        CFRelease(options);
        return modes;
      }

      CGDisplayModeRef mode_at(CFArrayRef modes, CFIndex i) {
        return (CGDisplayModeRef) CFArrayGetValueAtIndex(modes, i);
      }
    }  // namespace

    std::optional<scale_state_t> scale_state(const std::vector<display_mode_t> &modes, const display_mode_t &current, double inches) {
      const auto standard = std::find_if(modes.begin(), modes.end(), [](const auto &m) { return m.is_default; });
      if (standard == modes.end()) {
        return std::nullopt;
      }
      const double width = standard->width;
      const double height = standard->height;
      const double panel_height = inches * height / std::hypot(width, height);
      const double lowest = MIN_SHORT_SIDE * std::max(1.0, height / width);
      const double highest = std::min<double>(standard->pixel_height, MAX_PPI * panel_height);

      const auto usable = [&](const display_mode_t &m) {
        const bool same_shape = std::abs(static_cast<double>(m.width) / m.height - width / height) <= 0.01;
        return same_kind(m, current) && same_shape && m.height >= lowest && m.height <= highest;
      };
      if (!usable(current)) {
        return std::nullopt;
      }

      // 高度离 target 不到 half 的模式里挑一个：推荐的在里面就用它（大显示器一段里有好几个，挑了别的它就选不到了），不然取最近的。
      // 这里不看现在用的是哪个：照着它挑的话，选了一档以后整排跟着变，刚选的那档可能反而不在里面（25 寸 4K 从 1440 选 720）
      const auto pick = [&](double target, double half) {
        const display_mode_t *best = nullptr;
        double best_off = 0;
        for (const auto &m : modes) {
          double off = std::abs(m.height - target);
          if (!usable(m) || off > half) {
            continue;
          }
          off = m.is_default ? -1 : off;
          if (!best || off < best_off) {
            best = &m;
            best_off = off;
          }
        }
        return best;
      };

      // 先找起点：字的大小最合适的那一档，附近没有就往小找，再往大找
      const double comfortable = COMFORTABLE_PPI * panel_height;
      const double half = comfortable / 12;
      const display_mode_t *base = nullptr;
      for (double at = comfortable; !base && at + half >= lowest; at -= half) {
        base = pick(at, half);
      }
      for (double at = comfortable; !base && at - half <= highest; at += half) {
        base = pick(at, half);
      }
      if (!base) {
        return std::nullopt;
      }

      // 从起点往两边走，每隔六分之一留一档。两边轮着来，超过五档时大字和小字两头都还有得选（系统设置是先往小字走，大字那头会被挤掉）
      const double stride = base->height / 6.0;
      std::vector<scale_step_t> steps {to_step(*base)};
      double up = base->height + stride;
      double down = base->height - stride;
      const auto walk = [&](double &at, double by) {
        if (steps.size() < MAX_STEPS) {
          const auto *found = pick(at, stride / 2);
          if (found) {
            steps.push_back(to_step(*found));
          }
          at = (found ? found->height : at) + by;
        }
      };
      while (steps.size() < MAX_STEPS && (up - stride / 2 <= highest || down + stride / 2 >= lowest)) {
        walk(up, stride);
        walk(down, -stride);
      }

      // 默认的和现在用的总要在这排里：现在用的可能是在“显示所有分辨率”里挑的；选过别的档以后，默认的也可能不在（22 寸 4K）。
      // 还有空位就加上，满了就顶替最近的一档，不顶替默认的
      for (const auto &m : {*standard, current}) {
        const auto step = to_step(m);
        if (!usable(m) || std::find(steps.begin(), steps.end(), step) != steps.end()) {
          continue;
        }
        if (steps.size() < MAX_STEPS) {
          steps.push_back(step);
          continue;
        }
        const auto off = [&](const scale_step_t &s) {
          return s == to_step(*standard) ? HUGE_VAL : std::abs(static_cast<double>(s.looks_like_height) - m.height);
        };
        *std::min_element(steps.begin(), steps.end(), [&](const auto &a, const auto &b) { return off(a) < off(b); }) = step;
      }
      std::sort(steps.begin(), steps.end(), [](const auto &a, const auto &b) { return a.looks_like_height < b.looks_like_height; });
      return scale_state_t {.current = to_step(current), .recommended = to_step(*standard), .steps = std::move(steps)};
    }

    std::string scale_failure() {
      return failure;
    }

  }  // namespace mac

  std::optional<scale_state_t> read_scale(const std::string &name) {
    using namespace mac;
    const auto id = parse_id(name);
    const auto now = id ? current_mode(*id) : nullptr;
    const auto list = now ? all_modes(*id) : nullptr;
    if (!list) {
      return std::nullopt;
    }
    std::vector<display_mode_t> modes;
    for (CFIndex i = 0; i < CFArrayGetCount(list.get()); ++i) {
      if (CGDisplayModeIsUsableForDesktopGUI(mode_at(list.get(), i))) {
        modes.push_back(describe(mode_at(list.get(), i)));
      }
    }
    const auto size = CGDisplayScreenSize(*id);  // 毫米；系统不知道实际大小时按每英寸 72 点估一个，不会是 0
    return scale_state(modes, describe(now.get()), std::hypot(size.width, size.height) / 25.4);
  }

  std::optional<scale_value_t> read_scale_value(const std::string &name) {
    using namespace mac;
    const auto id = parse_id(name);
    const auto now = id ? current_mode(*id) : nullptr;
    return now ? std::optional(to_value(describe(now.get()))) : std::nullopt;
  }

  std::optional<scale_value_t> find_scale_value(const std::string &name, const scale_step_t &step) {
    const auto state = read_scale(name);
    if (!state || std::find(state->steps.begin(), state->steps.end(), step) == state->steps.end()) {
      return std::nullopt;
    }
    return scale_value_t {.looks_like_width = step.looks_like_width, .looks_like_height = step.looks_like_height};
  }

  bool set_scale(const std::string &name, const scale_value_t &value) {
    using namespace mac;
    const auto fail = [](std::string why) {
      failure = std::move(why);
      return false;
    };
    const auto id = parse_id(name);
    const auto now = id ? current_mode(*id) : nullptr;
    const auto list = now ? all_modes(*id) : nullptr;
    if (!list) {
      return fail("屏幕不在了");
    }
    const auto before = describe(now.get());
    if (same_kind(before, before) && to_value(before) == value) {
      return true;
    }
    CGDisplayModeRef wanted = nullptr;
    for (CFIndex i = 0; !wanted && i < CFArrayGetCount(list.get()); ++i) {
      const auto mode = describe(mode_at(list.get(), i));
      if (same_kind(mode, before) && to_value(mode) == value && CGDisplayModeIsUsableForDesktopGUI(mode_at(list.get(), i))) {
        wanted = mode_at(list.get(), i);
      }
    }
    if (!wanted) {
      return fail("没有这个显示模式");
    }

    CGDisplayConfigRef config = nullptr;
    auto error = CGBeginDisplayConfiguration(&config);
    if (error != kCGErrorSuccess) {
      return fail("CGBeginDisplayConfiguration " + std::to_string(error));
    }
    error = CGConfigureDisplayWithDisplayMode(config, *id, wanted, nullptr);
    if (error != kCGErrorSuccess) {
      CGCancelDisplayConfiguration(config);
      return fail("CGConfigureDisplayWithDisplayMode " + std::to_string(error));
    }
    error = CGCompleteDisplayConfiguration(config, kCGConfigureForAppOnly);
    if (error != kCGErrorSuccess) {
      return fail("CGCompleteDisplayConfiguration " + std::to_string(error));
    }

    // 回报的分辨率、重开的画面都要新的，等读回来一致再说成了
    for (const auto until = std::chrono::steady_clock::now() + CHANGE_TIMEOUT; std::chrono::steady_clock::now() < until; std::this_thread::sleep_for(std::chrono::milliseconds(50))) {
      const auto mode = current_mode(*id);
      if (mode && to_value(describe(mode.get())) == value) {
        return true;
      }
    }
    return fail("系统说改了，3 秒后读回来还不是这一档");
  }

}  // namespace meridiandesk::host
