// 剪贴板内容来源的判断（clipboardowner.h）。
#include "clipboardowner.h"

#include <QFileInfo>
#include <algorithm>
#include <iterator>
#include <utility>

#ifdef Q_OS_WIN
  #include <windows.h>
#endif

namespace meridiandesk::app {

  namespace {
    std::function<bool()> ownerProbe;
  }

  bool isRemoteToolExe(const QString &path) {
    // 按开头比：同一个软件有好几个进程（GameViewer、GameViewerServer 都是 UU 远程）。
    // 系统自带的远程桌面（mstsc、rdpclip）不算：它连的是第三台电脑，那里复制的要照常同步
    static const char *const names[] = {"gameviewer", "todesk", "sunlogin", "awesun", "rustdesk", "anydesk", "teamviewer"};
    const QString name = QFileInfo(path).fileName().toLower();
    return std::any_of(std::begin(names), std::end(names), [&name](const char *n) { return name.startsWith(QLatin1String(n)); });
  }

  bool clipboardFromRemoteTool() {
    if (ownerProbe) {
      return ownerProbe();
    }
#ifdef Q_OS_WIN
    DWORD pid = 0;
    if (const HWND owner = GetClipboardOwner()) {
      GetWindowThreadProcessId(owner, &pid);
    }
    if (pid == 0) {
      return false;
    }
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) {
      return false;
    }
    wchar_t path[MAX_PATH] = {};
    DWORD size = MAX_PATH;
    const bool ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    return ok && isRemoteToolExe(QString::fromWCharArray(path, static_cast<int>(size)).replace(QLatin1Char('\\'), QLatin1Char('/')));
#else
    return false;
#endif
  }

  void setClipboardOwnerProbe(std::function<bool()> probe) {
    ownerProbe = std::move(probe);
  }

}  // namespace meridiandesk::app
