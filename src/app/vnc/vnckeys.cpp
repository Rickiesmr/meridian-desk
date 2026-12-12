// 内置 VNC 查看器的键位换算（vnckeys.h）。keysym 数值取自 X11 keysymdef.h（RFB 协议 RFC 6143 7.5.4 规定用它）。
#include "vnckeys.h"

#include <QHash>

namespace meridiandesk::app::vnckeys {

  namespace {
    const QHash<int, quint32> &special() {
      static const QHash<int, quint32> table {
        {Qt::Key_Control, Command},  // 用户选的 Ctrl→Command
        {Qt::Key_Meta, Control},     // Win 键→Control
        {Qt::Key_Alt, Option},
        {Qt::Key_AltGr, Option},
        {Qt::Key_Shift, Shift},
        {Qt::Key_CapsLock, 0xffe5},
        {Qt::Key_Backspace, 0xff08},
        {Qt::Key_Tab, 0xff09},
        {Qt::Key_Backtab, 0xff09},
        {Qt::Key_Return, 0xff0d},
        {Qt::Key_Enter, 0xff8d},
        {Qt::Key_Escape, 0xff1b},
        {Qt::Key_Delete, 0xffff},
        {Qt::Key_Insert, 0xff63},
        {Qt::Key_Home, 0xff50},
        {Qt::Key_End, 0xff57},
        {Qt::Key_PageUp, 0xff55},
        {Qt::Key_PageDown, 0xff56},
        {Qt::Key_Left, 0xff51},
        {Qt::Key_Up, 0xff52},
        {Qt::Key_Right, 0xff53},
        {Qt::Key_Down, 0xff54},
        {Qt::Key_Space, 0x20},
      };
      return table;
    }
  }  // namespace

  quint32 keysymFor(int key, const QString &text, Qt::KeyboardModifiers mods) {
    if (auto it = special().constFind(key); it != special().constEnd()) {
      return it.value();
    }
    if (key >= Qt::Key_F1 && key <= Qt::Key_F12) {
      return 0xffbe + quint32(key - Qt::Key_F1);
    }
    // 没按 Ctrl / Win 时用这次按键产生的字符：Shift+1 发 “!”，和 Mac 键盘按出来的一致
    const bool chord = mods & (Qt::ControlModifier | Qt::MetaModifier);
    if (!chord && text.size() == 1 && text.at(0).unicode() >= 0x20) {
      const quint32 cp = text.at(0).unicode();
      return cp < 0x100 ? cp : 0x01000000 | cp;  // Latin-1 以外的字符按 keysym 的 Unicode 写法
    }
    // 按着 Ctrl（= Command）时字符是控制字符，按键名推：Ctrl+C → Command + “c”
    if (key >= Qt::Key_A && key <= Qt::Key_Z) {
      return (mods & Qt::ShiftModifier) ? quint32(key) : quint32(key) - 'A' + 'a';
    }
    if (key >= 0x20 && key <= 0x7e) {
      return quint32(key);
    }
    return 0;
  }

}  // namespace meridiandesk::app::vnckeys
