// 内置 VNC 查看器的键位换算（R-010、D-12，K-08b）：Win 键盘的按键 → 发给 Mac 屏幕共享的 X11 keysym。
// 修饰键按用户 2026-12-09 选的“Ctrl→Command”：Ctrl 当 Command（Ctrl+C / V 在 Mac 上就是复制粘贴），Win 键当 Control，Alt 当 Option。
// 放弃了“按位置对应”（Win 键→Command）：Win 用户要改按 Win+C 复制，而且 Win 键常被系统自己截走（开始菜单）。
// Command 发 Super_L：Mac 屏幕共享把 Super 当 Command（真机待验，见 evidence.md「K-08b 还要真机验的」）。
#pragma once

#include <QString>
#include <Qt>

namespace meridiandesk::app::vnckeys {

  constexpr quint32 Command = 0xffeb;  // XK_Super_L
  constexpr quint32 Control = 0xffe3;  // XK_Control_L
  constexpr quint32 Option = 0xffe9;   // XK_Alt_L
  constexpr quint32 Shift = 0xffe1;    // XK_Shift_L

  /// 一次按键对应的 keysym；0 表示不发（比如输入法组字中的键）。
  /// key 是 Qt::Key，text 是这次按键产生的字符（按着 Ctrl 时是控制字符，改用 key 推算）。
  quint32 keysymFor(int key, const QString &text, Qt::KeyboardModifiers mods);

}  // namespace meridiandesk::app::vnckeys
