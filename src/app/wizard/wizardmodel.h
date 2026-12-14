// 首次向导的视图模型（design.md 3b「视图模型」WizardModel；R-002 登录组网、R-003 允许被控）。
// 订阅 ipc.WatchAccount 看登录状态；点“用 Tailscale 账号登录”时向组网服务要登录地址、在浏览器里打开，
// 用户在浏览器里授权后组网服务推来“已登录”，向导自动往下走。允许被控那一步用 HostModel。
#pragma once

#include <QObject>
#include <QGrpcServerStream>
#include <QTimer>

#include <memory>

#include "../ipc/ipcclient.h"

namespace meridiandesk::app {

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
    /// 这次登录的浏览器地址（还没拿到时为空）：等待页「复制登录链接」用，换个浏览器打开
    Q_PROPERTY(QString loginUrl READ loginUrl NOTIFY changed)
    /// 等浏览器授权的截止时刻（自 1970 年起的毫秒，不在等时为 0）：等待页显示还剩几分几秒（R-032）
    Q_PROPERTY(qint64 loginDeadline READ loginDeadline NOTIFY changed)
    /// 拿到登录地址后系统没能打开浏览器（没设默认浏览器、被安全软件拦）：等待页把链接摆出来请用户复制（2026-12-14 用户）
    Q_PROPERTY(bool browserFailed READ browserFailed NOTIFY changed)
    /// 设置页点了「退出登录」、组网服务还没回（R-042）
    Q_PROPERTY(bool logoutBusy READ logoutBusy NOTIFY changed)
    /// 退出登录没成功时给用户看的话
    Q_PROPERTY(QString logoutError READ logoutError NOTIFY changed)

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
    QString loginUrl() const { return m_waiting ? m_url : QString(); }
    qint64 loginDeadline() const { return m_waiting ? m_deadline : 0; }
    bool browserFailed() const { return m_waiting && m_browserFailed; }
    bool logoutBusy() const { return m_logoutBusy; }
    QString logoutError() const { return m_logoutError; }

    /// 点“用 Tailscale 账号登录”：要登录地址，在浏览器里打开
    Q_INVOKABLE void login();
    /// 点“没看到浏览器？再打开一次”
    Q_INVOKABLE void reopen();
    /// 等待页点「取消」：回到还没点登录的样子（浏览器里那页留着也没关系，地址下次重新要）
    Q_INVOKABLE void cancelLogin();
    /// 等待页点「复制登录链接」：默认浏览器不对时，粘到别的浏览器里打开
    Q_INVOKABLE void copyLink();
    /// 设置页确认「退出登录」（R-042）：作废本机的组网登录，成功后发 loggedOut，Shell 重新走登录向导
    Q_INVOKABLE void logout();

  signals:
    /// 账号状态或登录进度变了
    void changed();
    /// 退出登录成功
    void loggedOut();

  private:
    /// 订阅组网服务的账号推送；断了 1 秒后重订
    void subscribe();

    std::unique_ptr<QGrpcServerStream> m_stream;
    pb::Account m_account;
    bool m_known = false;
    bool m_waiting = false;
    QString m_url;
    bool m_browserFailed = false;  // 上次打开登录地址时系统说打不开
    qint64 m_deadline = 0;
    int m_loginSeq = 0;  // 第几次点登录：取消后再点，前一次晚到的回复不算数
    QString m_loginError;
    QTimer m_timeout;  // 等浏览器授权的时限
    bool m_logoutBusy = false;
    QString m_logoutError;
  };

}  // namespace meridiandesk::app
