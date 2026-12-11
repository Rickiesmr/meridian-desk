// Mac 上推流进程自己的系统权限（需求 003 R-040，沿用 R-003）：屏幕录制、辅助功能都按程序授权，授权对象就是推流进程，
// 所以只能由它自己查、自己把自己加进系统设置的列表。onedesk_host.cpp 每 2 秒查一次报给组网服务（hostctl.ReportPermissions），
// 首次向导和本机设置据此打勾。只在 Mac 上编译。
#pragma once

namespace onedesk::host::mac {

  /// 此刻有没有屏幕录制权限。
  bool screen_recording();

  /// 此刻有没有辅助功能权限（注入键盘鼠标要它）。
  bool accessibility();

  /// 把本进程加进系统设置「屏幕录制」「辅助功能」两个列表（系统会弹一次提示），用户进去只要打开开关，不用自己点“+”找程序。
  /// 已授权的那项不会再弹。
  void register_in_settings();

}  // namespace onedesk::host::mac
