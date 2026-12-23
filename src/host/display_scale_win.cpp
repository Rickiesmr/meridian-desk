// display_scale.h 的 Win 实现：DisplayConfigGet/SetDeviceInfo 的类型 -3（读）、-4（改），系统设置自己用的就是这一对。
//
// 微软没写进文档。放弃的别的办法：SPI_SETLOGICALDPIOVERRIDE 一改就是全部屏幕、也读不回来；改注册表要注销才生效
// （2026-12-22 在 build 26300 上逐个比过，记录在 specs/001-一体化远控/evidence/smooth-scale-1222/scale-win.md）。
// 改完立刻生效、长期有效，写进这个会话里登录的那个人的设置，不看调用的进程是谁：推流进程是 SYSTEM 也没关系。
#include "display_scale_win.h"

#include "displays_win.h"

#include <sddl.h>
#include <wtsapi32.h>

#include <algorithm>
#include <thread>

namespace meridiandesk::host {

  namespace win {

    namespace {
      constexpr auto GET_SCALE = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-3);
      constexpr auto SET_SCALE = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-4);

      struct get_scale_t {
        DISPLAYCONFIG_DEVICE_INFO_HEADER header;
        INT32 min;
        INT32 current;
        INT32 max;
      };

      struct set_scale_t {
        DISPLAYCONFIG_DEVICE_INFO_HEADER header;
        INT32 step;
      };

      // 系统按大小认版本，差一个字节就回 87
      static_assert(sizeof(get_scale_t) == 32 && sizeof(set_scale_t) == 24);

      std::string failure;  // 见 scale_failure

      std::optional<source_t> find_source(const std::string &name) {
        for (auto &s : active_sources()) {
          if (s.name == name) {
            return s;
          }
        }
        return std::nullopt;
      }

      std::optional<relative_scale_t> read_relative(const source_t &source) {
        get_scale_t get {};
        get.header = {GET_SCALE, sizeof(get), source.adapter, source.id};  // 要的是画面源的编号，填显示器的编号会回 87
        if (DisplayConfigGetDeviceInfo(&get.header) != ERROR_SUCCESS) {
          return std::nullopt;
        }
        return relative_scale_t {get.min, get.current, get.max};
      }

      std::optional<relative_scale_t> read_relative(const std::string &name) {
        const auto source = find_source(name);
        return source ? read_relative(*source) : std::nullopt;
      }

      bool apply(const std::string &name, int step) {
        const auto source = find_source(name);
        const auto now = source ? read_relative(*source) : std::nullopt;
        if (!now || step < now->min || step > now->max) {  // 必须自己拦：超出范围的数系统不拒绝，照存不误
          failure = "这块屏幕此刻不在，或者现在的分辨率没有这一格";
          return false;
        }
        set_scale_t set {};
        set.header = {SET_SCALE, sizeof(set), source->adapter, source->id};
        set.step = step;
        if (const auto result = DisplayConfigSetDeviceInfo(&set.header); result != ERROR_SUCCESS) {
          failure = "DisplayConfigSetDeviceInfo 回了 " + std::to_string(result);
          return false;
        }
        const auto after = read_relative(*source);
        if (!after || after->current != step) {
          failure = "系统说改好了，读回来是第 " + (after ? std::to_string(after->current) : std::string("?")) + " 格";
          return false;
        }
        return true;
      }
    }  // namespace

    std::optional<scale_state_t> scale_state(const relative_scale_t &r) {
      const int recommended = -r.min;
      if (r.min > 0 || r.max < 0 || r.current < r.min || r.current > r.max || recommended + r.max >= static_cast<int>(SCALE_STEPS.size())) {
        return std::nullopt;
      }
      scale_state_t s;
      s.current.percent = SCALE_STEPS[recommended + r.current];
      s.recommended.percent = SCALE_STEPS[recommended];
      for (int i = 0; i <= recommended + r.max; ++i) {
        s.steps.push_back({.percent = SCALE_STEPS[i]});
      }
      return s;
    }

    std::optional<int> relative_step(const relative_scale_t &r, unsigned percent) {
      const auto state = scale_state(r);
      if (!state) {
        return std::nullopt;
      }
      const auto it = std::find(state->steps.begin(), state->steps.end(), scale_step_t {.percent = percent});
      if (it == state->steps.end()) {
        return std::nullopt;
      }
      return static_cast<int>(it - state->steps.begin()) + r.min;
    }

    std::string session_user() {
      DWORD session = 0;
      HANDLE token = nullptr;
      ProcessIdToSessionId(GetCurrentProcessId(), &session);
      // 只有 SYSTEM 能要别人的令牌。不是 SYSTEM 就是开发时本人在自己的会话里起的，取自己的；
      // 别的失败（登录界面上没人）不能这么退，不然会把 SYSTEM 当成登录的人
      if (!WTSQueryUserToken(session, &token) && (GetLastError() != ERROR_PRIVILEGE_NOT_HELD || !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))) {
        return {};
      }
      alignas(TOKEN_USER) BYTE user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
      DWORD size = 0;
      LPSTR text = nullptr;
      const bool ok = GetTokenInformation(token, TokenUser, user, sizeof(user), &size) && ConvertSidToStringSidA(reinterpret_cast<TOKEN_USER *>(user)->User.Sid, &text);
      CloseHandle(token);
      const std::string sid = ok ? text : "";
      LocalFree(text);
      return sid;
    }

    std::string scale_failure() {
      return failure;
    }

  }  // namespace win

  std::optional<scale_state_t> read_scale(const std::string &name) {
    // 没人登录时改的是登录界面自己的设置，人一登录就换成他自己的那份，改了等于没改：不给选
    if (win::session_user().empty()) {
      return std::nullopt;
    }
    const auto relative = win::read_relative(name);
    return relative ? win::scale_state(*relative) : std::nullopt;
  }

  std::optional<scale_value_t> read_scale_value(const std::string &name) {
    const auto relative = win::read_relative(name);
    return relative && win::scale_state(*relative) ? std::optional(scale_value_t {.relative = relative->current}) : std::nullopt;
  }

  std::optional<scale_value_t> find_scale_value(const std::string &name, const scale_step_t &step) {
    const auto relative = win::read_relative(name);
    const auto found = relative ? win::relative_step(*relative, step.percent) : std::nullopt;
    return found ? std::optional(scale_value_t {.relative = *found}) : std::nullopt;
  }

  bool set_scale(const std::string &name, const scale_value_t &value) {
    // 系统改的时候会给所有窗口发消息并等它们处理：调用的线程要是自己有窗口（Qt 的事件循环就有一个隐藏的），可能互相等住
    bool ok = false;
    std::thread([&] { ok = win::apply(name, value.relative); }).join();
    return ok;
  }

}  // namespace meridiandesk::host
