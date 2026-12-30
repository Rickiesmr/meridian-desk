// 剪贴板里现在的内容是不是别的远程软件放的（R-007、R-029；bugfix.md 2026-12-30）。
// 远程软件替对方放进来的内容多半是“等人来读，再去另一台电脑现取”。两台电脑之间同时开着它和我们时，两边都在读、
// 都占着剪贴板等对方，谁也等不到：主线程停住（画面、操作一起停），整台电脑也复制粘贴不了。所以读之前先问一句，是就不读。
#pragma once

#include <QString>

#include <functional>

namespace meridiandesk::app {

  /// 这个程序（文件路径或文件名）是不是会同步剪贴板的远程软件
  bool isRemoteToolExe(const QString &path);

  /// 剪贴板里现在的内容是别的远程软件放的，不要读。只看是谁放的，不打开剪贴板，不会卡。只在 Windows 上认得出，其他系统总是 false
  bool clipboardFromRemoteTool();

  /// 测试用：换掉 clipboardFromRemoteTool 的判断，传空恢复
  void setClipboardOwnerProbe(std::function<bool()> probe);

}  // namespace meridiandesk::app
