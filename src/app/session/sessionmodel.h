// 控制端一次连接的视图模型（design.md 3b「视图模型」SessionModel；R-005 不输 PIN 出画面、R-006 请求控制）。
// 点连接 → ipc.Connect（流在整个会话期间开着）→ 等对方允许 → 拿到放行（Grant）→ 用放行里的地址和钉住的推流服务端证书
// 建一台 moonlight 的 NvComputer，带上放行码开流（补丁 client-skip-pin）→ 交给 moonlight 的 StreamSegue 出画面。
#pragma once

#include <QObject>
#include <QPointer>

#include "../ipc/ipcclient.h"
#include "streaming/session.h"

namespace onedesk::app {

  /// 给 QML 用的“当前这次连接”。同一时间只有一次连接（串流窗口只有一个）。
  class SessionModel: public QObject {
    Q_OBJECT
    /// 进行到哪一步
    Q_PROPERTY(Phase phase READ phase NOTIFY changed)
    /// 连的是哪台电脑（显示名）
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY changed)
    /// 等对方允许：剩余秒数
    Q_PROPERTY(int secondsLeft READ secondsLeft NOTIFY changed)
    /// 等对方允许：前面还有几个请求在排队
    Q_PROPERTY(int queuePosition READ queuePosition NOTIFY changed)
    /// 失败或结束时给用户看的一句话（errors.md 的界面文字）
    Q_PROPERTY(QString message READ message NOTIFY changed)

  public:
    /// 连接进行到的步骤
    enum Phase {
      Idle,  ///< 没有连接
      Asking,  ///< 已发请求，还没回音
      Waiting,  ///< 等对方点允许
      Preparing,  ///< 已放行，正在和推流进程握手
      Streaming,  ///< 串流窗口已打开
      Failed,  ///< 被拒、出错或会话已结束，message 说明原因
    };
    Q_ENUM(Phase)

    /// 建好时没有连接
    explicit SessionModel(QObject *parent = nullptr);

    /// 连接一台电脑（显示器 0）。已有连接时忽略。
    Q_INVOKABLE void connectTo(const QString &deviceId, const QString &deviceName);

    /// 等待中取消请求，或串流中断开；都会让组网服务结束这次请求。
    Q_INVOKABLE void cancel();

    /// 看完失败原因，回到没有连接
    Q_INVOKABLE void dismiss();

    /// 取走已准备好的 moonlight Session（交给 StreamSegue，所有权归 QML，和 moonlight 自己的 AppModel 一样）
    Q_INVOKABLE Session *takeSession();

    Phase phase() const { return m_phase; }
    QString deviceName() const { return m_deviceName; }
    int secondsLeft() const { return m_secondsLeft; }
    int queuePosition() const { return m_queuePosition; }
    QString message() const { return m_message; }

  signals:
    /// 任一属性变了
    void changed();
    /// Session 已准备好：QML 调 takeSession() 后打开 StreamSegue；appName 是推流端的应用名（Desktop）
    void streamReady(const QString &appName);

  private:
    /// 处理 Connect 流里的一条更新
    void onUpdate(const pb::ConnectUpdate &u);
    /// 拿到放行：后台握手，成功后发 streamReady
    void onGrant(const pb::Grant &g);
    /// 进入失败状态并记下原因
    void fail(const QString &message);

    Phase m_phase = Idle;
    QString m_deviceName;
    QString m_requestId;
    int m_secondsLeft = 0;
    int m_queuePosition = 0;
    QString m_message;
    std::unique_ptr<QGrpcServerStream> m_stream;
    QPointer<Session> m_session;
  };

  /// 本机推流客户端证书（moonlight 的 IdentityManager，每个系统用户一张）的 SHA-256 指纹，小写十六进制；
  /// 和推流进程 onedesk_host_x509.h 的算法一致（证书 DER 的 SHA-256）。
  QString clientCertSha256();

}  // namespace onedesk::app
