// R-033：后台模式在 Windows 任务栏通知区域放的 Meridian Desk 图标（术语表「托盘图标」）。
// 有了它，程序才出现在 Windows 设置「个性化 → 任务栏 → 其他系统托盘图标」里，用户可以把它收进隐藏的图标。
// 用系统的 Shell_NotifyIcon，没用 Qt 的 QSystemTrayIcon：那个在 Qt Widgets 里，主程序（moonlight）只用 QGuiApplication，
// 为一个图标加整套 Widgets 不值得。Mac 的菜单栏图标还没做（需求 003 待复核），Mac 上只有 openMainWindow 有实现：
// 用户点 App 图标时由后台模式调它打开主界面。
#pragma once

namespace meridiandesk::app {

  /// 通知区域图标。建在后台模式的主线程上（窗口消息由 Qt 的事件循环分发），析构时拿掉图标
  class TrayIcon {
  public:
    /// 建接收图标消息的隐藏窗口并加图标；任务栏还没起来（刚登录）时每 2 秒重试
    TrayIcon();
    /// 拿掉图标，后台模式退出后通知区域不留空图标
    ~TrayIcon();
    TrayIcon(const TrayIcon &) = delete;
    TrayIcon &operator=(const TrayIcon &) = delete;

    /// 打开主界面：已经开着就提到前面，没开就启动一个（主界面和后台模式是同一个程序，不带 --agent 就是主界面）
    static void openMainWindow();
    /// 托盘菜单「重启」：确认后关主窗口、请组网服务重启（ipc.RestartService），成功就自己退出，等新组网服务拉起；
    /// owner 是菜单所属的隐藏窗口（HWND），确认框挂在它上面
    static void restart(void *owner);
    /// 托盘菜单「退出」：确认后关主窗口、自己退出。再打开主窗口时会把后台模式拉回来
    static void quit(void *owner);

  private:
    void *m_window = nullptr;  // 接收图标消息的隐藏窗口（HWND）
  };

}  // namespace meridiandesk::app
