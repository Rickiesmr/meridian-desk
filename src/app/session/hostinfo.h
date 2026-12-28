// 放行后读对方推流进程的 serverinfo，它还没起来就等（R-006；bugfix.md 2026-12-28）。
#pragma once

#include <atomic>
#include <functional>

#include <QString>

class NvHTTP;

namespace meridiandesk::app {

  /// 等对方推流进程起来的上限（毫秒）。被控端放行后 60 秒内没开流就结束会话（timing.GrantTTL），留出后面握手和开流的时间
  constexpr int HOST_START_LIMIT_MS = 45000;

  /// 读 serverinfo；连不上（没回应、被拒绝）就一直再试到 limitMs，仍连不上抛最后一次的 QtNetworkReplyException。
  /// 组网服务一上线就能放行，推流进程却要再过几秒到几十秒才开始收连接；Windows 防火墙把发给没开的端口的包直接丢掉，
  /// 看起来是“没回应”，分不出是没起来还是真的不通，所以两种都等。
  /// 在后台线程里调用。stop 变成 true 就不再试；第一次没连上时调一次 onWaiting。
  QString waitServerInfo(NvHTTP &http, const std::atomic_bool &stop, const std::function<void()> &onWaiting, int limitMs = HOST_START_LIMIT_MS);

}  // namespace meridiandesk::app
