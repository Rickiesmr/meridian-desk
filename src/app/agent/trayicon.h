// R-033：后台模式在 Windows 任务栏通知区域放的 Meridian Desk 图标（术语表「托盘图标」）。
// 有了它，程序才出现在 Windows 设置「个性化 → 任务栏 → 其他系统托盘图标」里，用户可以把它收进隐藏的图标。
// 用系统的 Shell_NotifyIcon，没用 Qt 的 QSystemTrayIcon：那个在 Qt Widgets 里，主程序（moonlight）只用 QGuiApplication，
// 为一个图标加整套 Widgets 不值得。
// Mac 上是菜单栏右侧的图标（NSStatusItem，trayicon_mac.mm）：「打开 Meridian Desk」「退出 Meridian Desk」。没有它时后台模式
// 退不掉，App 也拖不进废纸篓（2026-12-14 用户：“之前装的无法卸载无法退出”）。用户点 App 图标时后台模式也调 openMainWindow。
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
#ifdef __APPLE__
    /// Mac：退出确认框开着。确认框会把后台模式叫到前台，这时不能当成“用户点了 App 图标”去开主界面（meridiandeskui.cpp）
    static bool dialogOpen();
#endif

  private:
    void *m_window = nullptr;  // Win：接收图标消息的隐藏窗口（HWND）；Mac：菜单栏图标（NSStatusItem）
  };

}  // namespace meridiandesk::app
