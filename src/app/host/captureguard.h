// 被控提示条不进推给控制方的画面（R-012“提示条不出现在推给控制方的画面里”，T-R012-3；design.md 安全设计「被控提示条」）。
// 推流进程采集的是整块屏幕，提示条窗口要告诉系统“采集时跳过我”：
//   - Win：SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)，桌面复制（Sunshine 的默认采集）和 Windows.Graphics.Capture 都认，Win 10 2004 起有；
//   - Mac：NSWindow.sharingType = NSWindowSharingNone。有开发者反馈 macOS 15 起 ScreenCaptureKit 不一定认它，要在真机上验
//     （T-R012-3，evidence.md）；不认时推流进程那边把提示条窗口从采集里排除（随 Mac 推流补丁做）。
// 设不成功时提示条照样显示（电脑前的人必须看到），只记日志：宁可控制方看到提示条，也不能让电脑前的人看不到。
#pragma once

#include <QWindow>

namespace meridiandesk::app {

  /// 让这个窗口不出现在屏幕采集里。窗口要已经创建（有平台窗口），在显示前调。返回系统是否接受。
  bool excludeFromCapture(QWindow *window);

  /// 一句话描述这个窗口在系统里的采集和输入状态（Win：显示亲和性、是否鼠标穿透、是否不抢焦点），写日志用；
  /// 防窥画面（R-037）显示时记一行，出了“控制的人看到代码”“点不动”这类问题时能对证。其他平台返回空。
  QString captureState(QWindow *window);

}  // namespace meridiandesk::app
