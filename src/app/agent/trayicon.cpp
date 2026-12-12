// 通知区域图标的实现（trayicon.h，R-033）。
#include "trayicon.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDeadlineTimer>
#include <QFileInfo>
#include <QProcess>

#include "../ipc/ipcclient.h"
#include "../meridiandeskui.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>
#endif

namespace meridiandesk::app {

#ifdef Q_OS_WIN
  namespace {
    constexpr UINT trayMessage = WM_APP + 1;
    constexpr UINT iconId = 1;
    constexpr UINT openCommand = 1;
    constexpr UINT restartCommand = 2;
    constexpr UINT quitCommand = 3;
    constexpr UINT_PTR retryTimer = 1;
    constexpr wchar_t windowClass[] = L"MeridianDeskTray";
    // 资源管理器（任务栏）重启后广播这条消息，图标要重新加；它只发给顶层窗口，所以隐藏窗口不能是 HWND_MESSAGE
    UINT taskbarCreated = 0;
    HICON icon = nullptr;
    QDeadlineTimer lastLaunch;  // 刚启动过主界面：回车会连发两次“选中”，窗口还没出来时不要再开一个

    /// 主界面的窗口：标题正好是“Meridian Desk”、看得见、属于同名程序的另一个进程（后台模式自己的窗口标题不是这个）
    HWND findMainWindow() {
      struct Search {
        DWORD self;
        QString exe;
        HWND found;
      } search{GetCurrentProcessId(), QFileInfo(QCoreApplication::applicationFilePath()).fileName(), nullptr};
      EnumWindows(
          [](HWND hwnd, LPARAM data) -> BOOL {
            auto &s = *reinterpret_cast<Search *>(data);
            wchar_t title[32]{};
            if (!IsWindowVisible(hwnd) || GetWindowTextW(hwnd, title, ARRAYSIZE(title)) == 0 || wcscmp(title, L"Meridian Desk") != 0) {
              return TRUE;
            }
            DWORD pid = 0;
            GetWindowThreadProcessId(hwnd, &pid);
            if (pid == s.self) return TRUE;
            const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!process) return TRUE;
            wchar_t image[MAX_PATH * 4]{};
            DWORD size = ARRAYSIZE(image);
            const bool ours = QueryFullProcessImageNameW(process, 0, image, &size) &&
                              QFileInfo(QString::fromWCharArray(image, int(size))).fileName().compare(s.exe, Qt::CaseInsensitive) == 0;
            CloseHandle(process);
            if (!ours) return TRUE;
            s.found = hwnd;
            return FALSE;
          },
          reinterpret_cast<LPARAM>(&search));
      return search.found;
    }

    NOTIFYICONDATAW iconData(HWND hwnd) {
      NOTIFYICONDATAW data{};
      data.cbSize = sizeof data;
      data.hWnd = hwnd;
      data.uID = iconId;  // 不用 guidItem：GUID 和程序路径绑定，开发版和安装版路径不同会加不上
      return data;
    }

    bool addIcon(HWND hwnd) {
      if (!icon) {
        // 程序资源里的第 1 个图标就是品牌图标（packaging/win/meridian.rc），按小图标尺寸取，免得系统缩放发糊
        icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON,
                                             GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
        if (!icon) icon = LoadIconW(nullptr, IDI_APPLICATION);
      }
      NOTIFYICONDATAW data = iconData(hwnd);
      data.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
      data.uCallbackMessage = trayMessage;
      data.hIcon = icon;
      wcscpy_s(data.szTip, L"Meridian Desk");
      if (!Shell_NotifyIconW(NIM_ADD, &data) && !Shell_NotifyIconW(NIM_MODIFY, &data)) {
        return false;
      }
      // 第 4 版：单击发 NIN_SELECT、键盘选中发 NIN_KEYSELECT、右键发 WM_CONTEXTMENU（带坐标），提示文字由系统显示
      data.uVersion = NOTIFYICON_VERSION_4;
      Shell_NotifyIconW(NIM_SETVERSION, &data);
      return true;
    }

    /// 让右键菜单跟着系统深浅色走。Windows 没有公开接口，用 uxtheme 里大家都在用的两个序号函数（1903 起：135 是
    /// SetPreferredAppMode，136 是 FlushMenuThemes）；拿不到就是浅色菜单，不影响功能
    void allowDarkMenus() {
      const HMODULE uxtheme = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
      if (!uxtheme) return;
      using SetMode = int(WINAPI *)(int);
      using Flush = void(WINAPI *)();
      if (auto setMode = reinterpret_cast<SetMode>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(135)))) setMode(1);  // 1 = 跟随系统
      if (auto flush = reinterpret_cast<Flush>(GetProcAddress(uxtheme, MAKEINTRESOURCEA(136)))) flush();
    }

    void showMenu(HWND hwnd, POINT at) {
      const HMENU menu = CreatePopupMenu();
      AppendMenuW(menu, MF_STRING, openCommand, L"打开 Meridian Desk");
      SetMenuDefaultItem(menu, openCommand, FALSE);
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      // 「重启」「退出」是用户 2026-12-11 要的。退出后这台电脑不能被控（被控提示条由后台模式画，R-012），
      // 再打开 Meridian Desk 时主窗口把后台模式拉回来（ensureAgentRunning）
      AppendMenuW(menu, MF_STRING, restartCommand, L"重启");
      AppendMenuW(menu, MF_STRING, quitCommand, L"退出");
      AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
      AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L"正在后台运行");
      SetForegroundWindow(hwnd);  // 不先这样，点菜单外面时菜单不收起（TrackPopupMenu 文档里的要求）
      const UINT align = GetSystemMetrics(SM_MENUDROPALIGNMENT) ? TPM_RIGHTALIGN : TPM_LEFTALIGN;
      const UINT chosen = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | align,
                                           at.x, at.y, hwnd, nullptr);
      PostMessageW(hwnd, WM_NULL, 0, 0);
      DestroyMenu(menu);
      if (chosen == openCommand) TrayIcon::openMainWindow();
      if (chosen == restartCommand) TrayIcon::restart(hwnd);
      if (chosen == quitCommand) TrayIcon::quit(hwnd);
    }

    LRESULT CALLBACK procedure(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
      if (message == trayMessage) {
        switch (LOWORD(lParam)) {
        case NIN_SELECT:
        case NIN_KEYSELECT:
          TrayIcon::openMainWindow();
          break;
        case WM_CONTEXTMENU:
          showMenu(hwnd, POINT{GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)});
          break;
        }
        return 0;
      }
      if (message == WM_TIMER && wParam == retryTimer) {
        if (addIcon(hwnd)) {
          KillTimer(hwnd, retryTimer);
          qInfo() << "meridiandesk: 通知区域图标加上了（重试）";
        }
        return 0;
      }
      if (taskbarCreated && message == taskbarCreated) {
        qInfo() << "meridiandesk: 任务栏重新建好，重新加通知区域图标" << addIcon(hwnd);
        return 0;
      }
      return DefWindowProcW(hwnd, message, wParam, lParam);
    }
  }  // namespace

  TrayIcon::TrayIcon() {
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc{};
    wc.lpfnWndProc = procedure;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = windowClass;
    RegisterClassW(&wc);
    const HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW, windowClass, L"Meridian Desk 通知区域", WS_POPUP, 0, 0, 0, 0, nullptr,
                                      nullptr, wc.hInstance, nullptr);
    if (!hwnd) {
      qWarning() << "meridiandesk: 建不了通知区域图标的窗口" << GetLastError();
      return;
    }
    m_window = hwnd;
    allowDarkMenus();
    if (addIcon(hwnd)) {
      qInfo() << "meridiandesk: 通知区域图标加上了";
    } else {
      // 刚登录时任务栏可能还没起来：每 2 秒再试；任务栏起来后也会广播 TaskbarCreated
      qInfo() << "meridiandesk: 通知区域图标暂时加不上，稍后再试" << GetLastError();
      SetTimer(hwnd, retryTimer, 2000, nullptr);
    }
  }

  TrayIcon::~TrayIcon() {
    if (!m_window) return;
    const HWND hwnd = static_cast<HWND>(m_window);
    NOTIFYICONDATAW data = iconData(hwnd);
    Shell_NotifyIconW(NIM_DELETE, &data);
    DestroyWindow(hwnd);
    UnregisterClassW(windowClass, GetModuleHandleW(nullptr));
    if (icon) {
      DestroyIcon(icon);
      icon = nullptr;
    }
  }

  namespace {
    bool confirm(HWND owner, const wchar_t *text) {
      return MessageBoxW(owner, text, L"Meridian Desk", MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND | MB_TOPMOST) == IDYES;
    }
  }  // namespace

  void TrayIcon::restart(void *owner) {
    const HWND hwnd = static_cast<HWND>(owner);
    if (!confirm(hwnd, L"重启 Meridian Desk：组网服务、后台程序和主窗口都重新启动，大约 10 秒后恢复。\n"
                       L"正在进行的远程控制会断开，也会重新尝试直连。\n\n要重启吗？")) {
      return;
    }
    const bool wasOpen = meridiandesk::ui::quitMainWindow();
    pb::RestartRequest req;
    req.setReopenUi(wasOpen);
    whenDone(ipc().RestartService(req), qApp, [hwnd, wasOpen](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = reply->read<pb::Result>();
      if (status.isOk() && r && r->code().isEmpty()) {
        qInfo() << "meridiandesk: 组网服务要重启了，后台模式先退出，等它起来后再被拉起";
        QCoreApplication::quit();
        return;
      }
      const QString why = r ? codeText(r->code()) : status.message();
      qWarning() << "meridiandesk: 重启组网服务没成功" << (r ? r->code() : status.message());
      const std::wstring text = (QStringLiteral("没能重启：") + why).toStdWString();
      MessageBoxW(hwnd, text.c_str(), L"Meridian Desk", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
      if (wasOpen) TrayIcon::openMainWindow();
    });
  }

  void TrayIcon::quit(void *owner) {
    if (!confirm(static_cast<HWND>(owner), L"退出后，这台电脑暂时不能被远程控制，正在进行的远程控制也会断开。\n"
                                           L"再打开 Meridian Desk 就恢复。\n\n要退出吗？")) {
      return;
    }
    meridiandesk::ui::quitMainWindow();
    qInfo() << "meridiandesk: 托盘菜单退出";
    QCoreApplication::quit();
  }

  void TrayIcon::openMainWindow() {
    if (const HWND main = findMainWindow()) {
      ShowWindow(main, IsIconic(main) ? SW_RESTORE : SW_SHOW);
      SetForegroundWindow(main);  // 点图标时系统把前台权交给了本进程，所以能把别的进程的窗口提到前面
      return;
    }
    if (!lastLaunch.hasExpired()) return;
    lastLaunch.setRemainingTime(3000);
    AllowSetForegroundWindow(ASFW_ANY);  // 新开的主界面要能自己到前台
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), {})) {
      qWarning() << "meridiandesk: 拉不起主界面";
    }
  }

#else
  TrayIcon::TrayIcon() = default;
  TrayIcon::~TrayIcon() = default;
  // Mac：后台模式在用户点 App 图标（访达、启动台、程序坞）时调这里（meridiandeskui.cpp runAgent）。
  // 主界面已开着时新进程把它叫到前面后自己退出（claimMainWindow），所以这里不用先找窗口。
  void TrayIcon::openMainWindow() {
    static QDeadlineTimer lastLaunch;  // 激活事件可能连着来几次，窗口还没出来时不要再开一个
    if (!lastLaunch.hasExpired()) return;
    lastLaunch.setRemainingTime(3000);
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), {})) {
      qWarning() << "meridiandesk: 拉不起主界面";
    }
  }
  void TrayIcon::restart(void *) {}
  void TrayIcon::quit(void *) {}
#endif

}  // namespace meridiandesk::app
