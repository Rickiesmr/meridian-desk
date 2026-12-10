// 首次向导的视图模型（design.md 3b「视图模型」WizardModel；R-002 登录组网、R-003 允许被控）。
// 订阅 ipc.WatchAccount 看登录状态；点“用 Tailscale 账号登录”时向组网服务要登录地址、在浏览器里打开，
// 用户在浏览器里授权后组网服务推来“已登录”，向导自动往下走。允许被控那一步用 HostModel。
#pragma once

#include <QObject>
#include <QGrpcServerStream>
#include <QTimer>

#include <memory>

#include "../ipc/ipcclient.h"

namespace onedesk::app {

  /// 给 QML WizardPage 和设备页（决定要不要先走向导）用的组网账号状态。
  class WizardModel: public QObject {
    Q_OBJECT
    /// 已经从组网服务读到过账号状态（读到之前不知道要不要走向导）
    Q_PROPERTY(bool known READ known NOTIFY changed)
    /// 已登录组网
    Q_PROPERTY(bool loggedIn READ loggedIn NOTIFY changed)
    /// 组网账号显示名
    Q_PROPERTY(QString displayName READ displayName NOTIFY changed)
    /// 本机组网地址
    Q_PROPERTY(QString address READ address NOTIFY changed)
    /// 检测到 Tailscale 官方客户端在运行（D-11：要先退出）
    Q_PROPERTY(bool officialClientRunning READ officialClientRunning NOTIFY changed)
    /// 本机开着的代理软件虚拟网卡名（R-030：设备页顶上提醒绕开），没有时为空
    Q_PROPERTY(QString proxyTun READ proxyTun NOTIFY changed)
    /// 登录这一步的状态
    Q_PROPERTY(LoginState loginState READ loginState NOTIFY changed)
    /// 登录出错时给用户看的话
    Q_PROPERTY(QString loginError READ loginError NOTIFY changed)

  public:
    /// 原型的四态：还没点、等浏览器里授权、没完成、已登录
    enum LoginState { Idle, Waiting, Failed, Ok };
    Q_ENUM(LoginState)

    /// 建好就开始订阅
    explicit WizardModel(QObject *parent = nullptr);

    bool known() const { return m_known; }
    bool loggedIn() const { return m_account.loggedIn(); }
    QString displayName() const { return m_account.displayName(); }
    QString address() const { return m_account.address(); }
    bool officialClientRunning() const { return m_account.officialClientRunning(); }
    QString proxyTun() const { return m_account.proxyTun(); }
    /// 登录进行到哪一态：已登录为 Ok，等浏览器时为 Waiting，超时或出错为 Failed
    LoginState loginState() const;
    QString loginError() const { return m_loginError; }

    /// 点“用 Tailscale 账号登录”：要登录地址，在浏览器里打开
    Q_INVOKABLE void login();
    /// 点“没看到浏览器？再打开一次”
    Q_INVOKABLE void reopen();

  signals:
    /// 账号状态或登录进度变了
    void changed();

  private:
    /// 订阅组网服务的账号推送；断了 1 秒后重订
    void subscribe();

    std::unique_ptr<QGrpcServerStream> m_stream;
    pb::Account m_account;
    bool m_known = false;
    bool m_waiting = false;
    QString m_url;
    QString m_loginError;
    QTimer m_timeout;  // 等浏览器授权的时限
  };

}  // namespace onedesk::app
