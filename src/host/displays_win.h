// Win 上此刻接着哪些屏幕：给推流进程报显示器清单用（K-04、R-044）。只读，不碰桌面复制，推流中也能调。
//
// 为什么不用 Sunshine 带的 libdisplaydevice：它在一块屏幕都没有时（显示器睡着了）每问一次记一条错误，
// 我们 10 秒问一次，2026-12-16 用户被控电脑的日志里因此有一万五千多行。
#pragma once

#ifndef NOMINMAX
  #define NOMINMAX  // windows.h 的 min/max 宏会弄坏后面的 std::min / std::max
#endif
#include <windows.h>

#include <cstdint>
#include <string>
#include <vector>

namespace meridiandesk::host::win {

  /// 一路正在输出的画面。复制模式下两块屏幕共用一路，缩放也只有一个，按第一块记。
  struct source_t {
    LUID adapter {};  ///< 哪块显卡。重启、驱动重装后会变，每次现查，不能存
    UINT32 id = 0;  ///< 这块显卡上的第几路
    std::string name;  ///< \\.\DISPLAYn，和 Sunshine 的采集名一样；拔插、重启后会变
    std::string monitor;  ///< 显示器的设备路径，插在同一个口上就不变：存盘认屏幕用
    bool primary = false;  ///< 是不是系统设定的主显示器
    uint32_t width = 0;  ///< 像素宽
    uint32_t height = 0;  ///< 像素高
  };

  /// 正在输出的全部画面；显示器都睡着时为空。
  std::vector<source_t> active_sources();

  /// 这一路是不是真的接着显示器。最后一块显示器消失后，Windows 不撤它的通路：仍标成“正在用”“可用”，名字也还在，
  /// 只有显示器的设备路径变空（2026-12-30 家里电脑关显示器实测；公司电脑那次两台都没了，清单里却一直有 1 块）。
  /// monitor 是 DisplayConfigGetDeviceInfo 给的设备路径，取不到就传空。
  bool really_connected(const DISPLAYCONFIG_PATH_INFO &path, const std::wstring &monitor);

  /// 确定一块能用的显示器都没有（R-048）。查询本身失败时返回假：那是没权限或正在换屏幕，不能当成没有显示器。
  bool no_active_display();

  /// 接在桌面上的显示器名，顺序和 Sunshine 列采集列表时一样（显卡、输出的枚举顺序），但不试能不能采集。
  std::vector<std::string> attached_displays();

}  // namespace meridiandesk::host::win
