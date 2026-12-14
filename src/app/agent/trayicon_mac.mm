// trayicon.h 的 Mac 实现：后台模式在菜单栏右侧放一个图标（NSStatusItem），菜单里「打开 Meridian Desk」「退出 Meridian Desk」。
// 2026-12-14 用户：“之前装的无法卸载无法退出，在活动监视器退出不了”“支持应用程序拉到垃圾站直接停止服务直接卸载”。
// 后台模式没有窗口、不进程坞，原来 Mac 上没有任何地方能退出它；launchd 又在它退出后重拉，访达因此一直认为 App 开着、
// 不让拖进废纸篓。现在点「退出」：确认后关主窗口、自己正常退出，launchd 不再重拉（service_darwin.go keepUnlessQuit），
// 组网服务 10 秒后停掉推流进程（node.Options.HostFollowsAgent），这时就能拖进废纸篓，组网服务随后自己卸掉（appwatch_darwin.go）。
// 用 AppKit 而不是 Qt 的 QSystemTrayIcon：那个在 Qt Widgets 里，主程序只用 QGuiApplication（trayicon.h 开头）。
#include "trayicon.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QDebug>
#include <QProcess>

#include "../meridiandeskui.h"

#import <AppKit/AppKit.h>

/// 菜单项的响应对象（AppKit 菜单要一个 Objective-C 对象接 action）
@interface MDStatusMenuTarget : NSObject
@end

@implementation MDStatusMenuTarget
- (void)open:(id)sender {
  meridiandesk::app::TrayIcon::openMainWindow();
}
- (void)quit:(id)sender {
  meridiandesk::app::TrayIcon::quit(nullptr);
}
@end

namespace meridiandesk::app {

  namespace {
    MDStatusMenuTarget *target = nil;  // 菜单项只弱引用 target，这里持有，进程结束前不释放
    bool confirming = false;           // 退出确认框开着（dialogOpen）

    NSMenuItem *menuItem(NSString *title, SEL action) {
      NSMenuItem *item = [[[NSMenuItem alloc] initWithTitle:title action:action keyEquivalent:@""] autorelease];
      item.target = target;
      return item;
    }
  }  // namespace

  TrayIcon::TrayIcon() {
    if (!target) target = [[MDStatusMenuTarget alloc] init];
    NSStatusItem *item = [[[NSStatusBar systemStatusBar] statusItemWithLength:NSSquareStatusItemLength] retain];
    // 系统符号做模板图，深色、浅色菜单栏自动换色；和程序坞图标（蓝底）不同，菜单栏图标按系统惯例用单色
    NSImage *image = [NSImage imageWithSystemSymbolName:@"display" accessibilityDescription:@"Meridian Desk"];
    [image setTemplate:YES];  // 不能写 image.template：template 是 C++ 关键字（.mm 按 Objective-C++ 编）
    item.button.image = image;
    item.button.toolTip = @"Meridian Desk";
    NSMenu *menu = [[[NSMenu alloc] initWithTitle:@"Meridian Desk"] autorelease];
    [menu addItem:menuItem(@"打开 Meridian Desk", @selector(open:))];
    [menu addItem:[NSMenuItem separatorItem]];
    [menu addItem:menuItem(@"退出 Meridian Desk", @selector(quit:))];
    item.menu = menu;
    m_window = item;
  }

  TrayIcon::~TrayIcon() {
    NSStatusItem *item = static_cast<NSStatusItem *>(m_window);
    if (item) {
      [[NSStatusBar systemStatusBar] removeStatusItem:item];
      [item release];
    }
  }

  // 后台模式在用户点 App 图标（访达、启动台、程序坞）和菜单栏「打开」时调这里（meridiandeskui.cpp runAgent）。
  // 主界面已开着时新进程把它叫到前面后自己退出（claimMainWindow），所以这里不用先找窗口。
  void TrayIcon::openMainWindow() {
    static QDeadlineTimer lastLaunch;  // 激活事件可能连着来几次，窗口还没出来时不要再开一个
    if (!lastLaunch.hasExpired()) return;
    lastLaunch.setRemainingTime(3000);
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), {})) {
      qWarning() << "meridiandesk: 拉不起主界面";
    }
  }

  bool TrayIcon::dialogOpen() { return confirming; }

  // Mac 没有「重启」菜单：组网服务重启要 root，后台模式请它重启的那条路（ipc.RestartService）只在 Win 托盘里用
  void TrayIcon::restart(void *) {}

  void TrayIcon::quit(void *) {
    NSAlert *alert = [[[NSAlert alloc] init] autorelease];
    alert.messageText = @"要退出 Meridian Desk 吗？";
    alert.informativeText = @"退出后，这台 Mac 暂时不能被远程控制，正在进行的远程控制也会断开。再打开 Meridian Desk 就恢复。\n\n"
                            @"要卸载的话，退出后把「应用程序」里的 Meridian Desk 拖进废纸篓。";
    [alert addButtonWithTitle:@"退出"];
    [alert addButtonWithTitle:@"取消"];
    confirming = true;
    [NSApp activate];  // 后台模式不在前台，不先激活的话确认框会躲在别的窗口后面
    const bool yes = [alert runModal] == NSAlertFirstButtonReturn;
    confirming = false;
    if (!yes) {
      return;
    }
    meridiandesk::ui::quitMainWindow();
    qInfo() << "meridiandesk: 菜单栏退出";
    QCoreApplication::quit();  // 正常退出（返回 0）：launchd 不再拉起后台模式
  }

}  // namespace meridiandesk::app
