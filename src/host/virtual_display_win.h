// 在 Windows 上加、撤虚拟显示器（R-048），规则在 virtual_display.h。
#pragma once

#include <functional>
#include <string>

namespace meridiandesk::host::win {

  /// 加一块虚拟显示器并等 Windows 用上它（最多 10 秒）。安装包没装驱动、驱动起不来时返回假并写日志。
  bool plug_virtual_display(const std::function<void(const std::string &)> &log);

  /// 除了自己加的那块，还有没有正在用的显示器。没加过、认不出是谁的都算没有。
  bool real_display_active();

  /// 撤掉。没加过时什么都不做。
  void unplug_virtual_display();

}  // namespace meridiandesk::host::win
