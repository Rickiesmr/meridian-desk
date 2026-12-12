// Mac 上主界面和后台模式共用一个 App（需求 003 R-041）时，两种进程在程序坞里该不该出现。
// Info.plist 设了 LSUIElement：默认谁都不进程坞、不占菜单栏，后台模式就这样一直在后台；主界面进程启动时自己切成普通 App。
// 2026-12-12 用户装 0.1.20 后反馈“关闭后这个无法退出，一直在运行”“现在打不开了”：当时没设 LSUIElement，
// 后台模式（launchd 拉起、退出就重拉）顶着程序坞图标退不掉，再点 App 图标时系统只把它叫到前面，主界面不出来。
#pragma once

namespace meridiandesk::app {

  /// 主界面进程调用：进程坞、菜单栏出现，并到前台。要在 QGuiApplication 建好之后调
  void showInDock();

}  // namespace meridiandesk::app
