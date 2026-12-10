// 后台模式的视图模型（design.md 3b「视图模型」AgentModel；R-012 被控时有提示条，单向门 U-4 先显示再推流）。
// 订阅 ipc.WatchHost：收到 show_banner 就让 ControlBanner 显示，真正画到屏幕上之后才回报 ReportBannerShown，
// 组网服务收到回报才放行推流——没有提示条就没有画面。每条 show_banner 都要回报（带回 show_seq）：解锁、刚登录后
// 组网服务重发提示条，限 1 秒 / 3 秒等这次回报（R-012 例外，K-05）。会话中同步剪贴板文本：控制端复制的写进本机剪贴板，
// 本机复制的推给控制端（K-04，D-13；只发给控制台会话里的后台模式，所以由它来做）。
// 通知（K-10，R-013）：我的电脑掉线、本机组网登录快过期（HostEvent.notice），以及本人 iPhone 在请求配对（HostEvent.pin_requested，
// R-019）都交给 NoticeStack 在屏幕右上角弹卡片；有新版本（K-12，R-014）也是。“去更新”“去输入 PIN”拉起主窗口停在本机设置。
// 允许弹窗随 K-06 接。
#pragma once

#include <QObject>
#include <QSet>

#include "../ipc/ipcclient.h"
#include "../session/clipboardsync.h"

namespace onedesk::app {

  /// 给 QML 后台模式用：当前要不要显示提示条、显示什么。
  class AgentModel: public QObject {
    Q_OBJECT
    /// 要显示提示条（本机正被控制或在重连宽限里）
    Q_PROPERTY(bool bannerVisible READ bannerVisible NOTIFY changed)
    /// 控制者显示名
    Q_PROPERTY(QString who READ who NOTIFY changed)
    /// 控制者用的电脑
    Q_PROPERTY(QString fromDevice READ fromDevice NOTIFY changed)
    /// 会话开始时间（RFC 3339，UTC）
    Q_PROPERTY(QString since READ since NOTIFY changed)
    /// 对方掉线、正在重连（60 秒宽限）
    Q_PROPERTY(bool reconnecting READ reconnecting NOTIFY changed)

  public:
    /// 建好就开始订阅
    explicit AgentModel(QObject *parent = nullptr);

    /// 提示条已经画到屏幕上：回报组网服务最近收到的那条 show_banner（同一条只报一次）
    Q_INVOKABLE void bannerShown();

    /// 提示条上点了“断开”：结束本机被控的会话（不会扩大任何权限，design.md 风险表）
    Q_INVOKABLE void endSession();

    /// 通知上点了“去更新”“去输入 PIN”：拉起主窗口，直接显示本机设置（环境变量 ONEDESK_START_VIEW，见 onedeskui.cpp）
    Q_INVOKABLE void openSettings();

    bool bannerVisible() const { return !m_requestId.isEmpty(); }
    QString who() const { return m_who; }
    QString fromDevice() const { return m_fromDevice; }
    QString since() const { return m_since; }
    bool reconnecting() const { return m_reconnecting; }

  signals:
    /// 任一属性变了
    void changed();
    /// 收到一条要回报的 show_banner：提示条要再画一帧，画好后调 bannerShown（提示条可能本来就显示着，不会有显示变化）
    void drawRequested();
    /// 要弹一条通知。kind：offline / key_expiry / update / pin；link 是卡片上按钮打开的网址（只有快过期时有：Tailscale 后台），可为空。
    /// update、pin 的按钮由 NoticeStack 接到 openSettings
    void noticeArrived(const QString &kind, const QString &title, const QString &text, const QString &link);

  private:
    /// 订阅 WatchHost；流断了 1 秒后重订
    void subscribe();
    /// 处理一条后台模式事件：提示条、剪贴板、通知
    void onEvent(const pb::HostEvent &e);
    /// 收起提示条
    void hide();

    QString m_requestId;
    QString m_who;
    QString m_fromDevice;
    QString m_since;
    bool m_reconnecting = false;
    quint32 m_showSeq = 0;
    QSet<QString> m_reported;  // 已回报的“请求编号/显示编号”
    std::unique_ptr<QGrpcServerStream> m_stream;
    ClipboardSync m_clip;  // 会话（提示条显示着）期间同步剪贴板
  };

}  // namespace onedesk::app
