// 后台模式的视图模型（design.md 3b「视图模型」AgentModel；R-012 被控时有提示条，单向门 U-4 先显示再推流）。
// 订阅 ipc.WatchHost：收到 show_banner 就让 ControlBanner 显示，真正画到屏幕上之后才回报 ReportBannerShown，
// 组网服务收到回报才放行推流——没有提示条就没有画面。每条 show_banner 都要回报（带回 show_seq）：解锁、刚登录后
// 组网服务重发提示条，限 1 秒 / 3 秒等这次回报（R-012 例外，K-05）。会话中同步剪贴板文本：控制端复制的写进本机剪贴板，
// 本机复制的推给控制端（K-04，D-13；只发给控制台会话里的后台模式，所以由它来做）。
// 通知（K-10，R-013）：我的电脑掉线、本机组网登录快过期（HostEvent.notice），以及本人 iPhone 在请求配对（HostEvent.pin_requested，
// R-019）都交给 NoticeStack 在屏幕右上角弹卡片；有新版本（K-12，R-014）也是。“去更新”“去输入 PIN”拉起主窗口停在本机设置。
// 允许弹窗（K-06，R-006）：HostEvent.ask_queue 是等电脑前的人回答的请求，队首显示在 AllowPrompt 里，点允许 / 拒绝调 AnswerRequest。
// 倒计时由组网服务掌握（60 秒到了它自己回“无人响应”并推新的队列），这里只按收到时的 seconds_left 往下数给人看。
// 文件传输窗口（R-047）：控制端要列、读、写的文件由 FileServer 在自己的线程里做，这里只负责第一次动文件时弹一条通知，
// 让电脑前的人知道；0.1.51 及以前的发送浮窗（R-031、R-035）没有了。
#pragma once

#include <QObject>
#include <QSet>
#include <QVariantList>

#include "../ipc/ipcclient.h"
#include "../session/clipboardsync.h"
#include "fileserver.h"

namespace meridiandesk::app {

  /// 给 QML 后台模式用：当前要不要显示提示条、显示什么。
  class AgentModel: public QObject {
    Q_OBJECT
    /// 当前被控会话的请求编号（防窥画面按它认是不是新的一次）；没被控时为空
    Q_PROPERTY(QString requestId READ requestId NOTIFY changed)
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
    /// 有等回答的允许请求（显示允许弹窗）
    Q_PROPERTY(bool askVisible READ askVisible NOTIFY askChanged)
    /// 队首请求者显示名
    Q_PROPERTY(QString askWho READ askWho NOTIFY askChanged)
    /// 队首请求者登录名（邮箱）
    Q_PROPERTY(QString askLogin READ askLogin NOTIFY askChanged)
    /// 队首请求者用的电脑
    Q_PROPERTY(QString askFrom READ askFrom NOTIFY askChanged)
    /// 队首请求是经公网直连来的（R-036）：名字是对方自报的，弹窗要提醒核实
    Q_PROPERTY(bool askDirect READ askDirect NOTIFY askChanged)
    /// 收到队列时队首还剩几秒
    Q_PROPERTY(int askSeconds READ askSeconds NOTIFY askChanged)
    /// 后面还有几个在排队
    Q_PROPERTY(int queued READ queued NOTIFY askChanged)
    /// 排在第二的人
    Q_PROPERTY(QString nextWho READ nextWho NOTIFY askChanged)

  public:
    /// 建好就开始订阅
    explicit AgentModel(QObject *parent = nullptr);

    /// 提示条已经画到屏幕上：回报组网服务最近收到的那条 show_banner（同一条只报一次）
    Q_INVOKABLE void bannerShown();

    /// 提示条上点了“断开”：结束本机被控的会话（不会扩大任何权限，design.md 风险表）
    Q_INVOKABLE void endSession();

    /// 允许弹窗上点了允许 / 拒绝；always 是勾了“总是允许此人”（只在允许时有用）
    Q_INVOKABLE void answer(bool allow, bool always);

    /// 通知上点了“去更新”“去输入 PIN”：拉起主窗口，直接显示本机设置（环境变量 MERIDIANDESK_START_VIEW，见 meridiandeskui.cpp）
    Q_INVOKABLE void openSettings();

    bool bannerVisible() const { return !m_requestId.isEmpty(); }
    QString requestId() const { return m_requestId; }
    QString who() const { return m_who; }
    QString fromDevice() const { return m_fromDevice; }
    QString since() const { return m_since; }
    bool reconnecting() const { return m_reconnecting; }
    bool askVisible() const { return !m_asks.isEmpty(); }
    QString askWho() const { return m_asks.isEmpty() ? QString() : m_asks.first().who(); }
    QString askLogin() const { return m_asks.isEmpty() ? QString() : m_asks.first().whoLogin(); }
    QString askFrom() const { return m_asks.isEmpty() ? QString() : m_asks.first().fromDevice(); }
    bool askDirect() const { return !m_asks.isEmpty() && m_asks.first().direct(); }
    int askSeconds() const { return m_asks.isEmpty() ? 0 : int(m_asks.first().secondsLeft()); }
    int queued() const { return m_asks.isEmpty() ? 0 : int(m_asks.size()) - 1; }
    QString nextWho() const { return m_asks.size() < 2 ? QString() : m_asks.at(1).who(); }

  signals:
    /// 任一属性变了
    void changed();
    /// 允许请求队列变了（新请求、有人回答、超时、对方取消）
    void askChanged();
    /// 收到一条要回报的 show_banner：提示条要再画一帧，画好后调 bannerShown（提示条可能本来就显示着，不会有显示变化）
    void drawRequested();
    /// 要弹一条通知。kind：offline / key_expiry / update / pin / files；link 是卡片上按钮打开的网址（只有快过期时有：Tailscale 后台），可为空。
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
    QList<pb::Ask> m_asks;  // 等回答的请求，队首在弹窗里
    QSet<QString> m_reported;  // 已回报的“请求编号/显示编号”
    std::unique_ptr<QGrpcServerStream> m_stream;
    ClipboardSync m_clip;  // 会话（提示条显示着）期间同步剪贴板
    /// 控制端用了文件传输、还没提示过就提示（一次会话一次）
    void noticeFiles();
    QString m_filesUsed;  // 用了文件传输、还没提示的会话
    FileServer m_fileServer;  // 替控制端动文件（R-047）
  };

}  // namespace meridiandesk::app
