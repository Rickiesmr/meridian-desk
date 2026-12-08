// 后台模式的视图模型（design.md 3b「视图模型」AgentModel；R-012 被控时有提示条，单向门 U-4 先显示再推流）。
// 订阅 ipc.WatchHost：收到 show_banner 就让 ControlBanner 显示，真正画到屏幕上之后才回报 ReportBannerShown，
// 组网服务收到回报才放行推流——没有提示条就没有画面。K-01 只接提示条；允许弹窗、剪贴板、通知随 K-03 起各切片接。
#pragma once

#include <QObject>
#include <QSet>

#include "../ipc/ipcclient.h"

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

    /// 提示条已经画到屏幕上：回报组网服务（同一次会话只报一次，内容更新不再报）
    Q_INVOKABLE void bannerShown();

    /// 提示条上点了“断开”：结束本机被控的会话（不会扩大任何权限，design.md 风险表）
    Q_INVOKABLE void endSession();

    bool bannerVisible() const { return !m_requestId.isEmpty(); }
    QString who() const { return m_who; }
    QString fromDevice() const { return m_fromDevice; }
    QString since() const { return m_since; }
    bool reconnecting() const { return m_reconnecting; }

  signals:
    /// 任一属性变了
    void changed();

  private:
    /// 订阅 WatchHost；流断了 1 秒后重订
    void subscribe();
    /// 处理一条后台模式事件（K-01 只处理提示条）
    void onEvent(const pb::HostEvent &e);
    /// 收起提示条
    void hide();

    QString m_requestId;
    QString m_who;
    QString m_fromDevice;
    QString m_since;
    bool m_reconnecting = false;
    QSet<QString> m_reported;
    std::unique_ptr<QGrpcServerStream> m_stream;
  };

}  // namespace onedesk::app
