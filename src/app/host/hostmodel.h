// 本机设置的视图模型（design.md 3b「视图模型」HostModel；R-003 允许被控与权限引导、R-016 防睡眠）。
// 读改组网服务的设置（ipc.GetSettings / UpdateSettings）。页面开着时每 2 秒重读一次：用户在系统设置里授了权，
// 推流进程回报给组网服务（hostctl.ReportPermissions），这里不用重启软件就能看到“已授权”（R-003）。
// iPhone 配对（R-019，K-11）：已配对名单和“在等你输入 PIN”的那次配对随设置一起读，输 PIN、取消配对各一个调用。
// 账号、关于、更新随 K-12 加进来。
#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantList>

#include "../ipc/ipcclient.h"

namespace meridiandesk::app {

  /// 给 QML HostSettingsPage、WizardPage 用的本机设置。
  class HostModel: public QObject {
    Q_OBJECT
    /// 已经从组网服务读到过设置
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    /// 「允许被控」
    Q_PROPERTY(bool allowControl READ allowControl NOTIFY changed)
    /// 「接着电源时不睡眠」
    Q_PROPERTY(bool noSleepOnPower READ noSleepOnPower NOTIFY changed)
    /// 「远程时暂停隔空投送」（R-045；设置页只在 Mac 上显示）
    Q_PROPERTY(bool pauseAirdrop READ pauseAirdrop NOTIFY changed)
    /// 「兜底远程桌面」（R-010）
    Q_PROPERTY(bool fallbackDesktop READ fallbackDesktop NOTIFY changed)
    /// 本机能不能开兜底（Win 家庭版没有远程桌面服务）
    Q_PROPERTY(bool fallbackSupported READ fallbackSupported NOTIFY changed)
    /// 打开兜底前要用户确认的一句话（R-010 安全基线：要有系统账号密码；Mac 还要打开屏幕共享）
    Q_PROPERTY(QString fallbackConfirmText READ fallbackConfirmText CONSTANT)
    /// 权限清单：每项 {name, granted}；name 就是界面上的字（屏幕录制 / 辅助功能 / 防火墙）
    Q_PROPERTY(QVariantList permissions READ permissions NOTIFY changed)
    /// 清单里每项都已授权
    Q_PROPERTY(bool permissionsOk READ permissionsOk NOTIFY changed)
    /// 推流程序没在跑的原因（ipc Settings.host_problem 的说明文字）；没问题时为空
    Q_PROPERTY(QString hostProblem READ hostProblem NOTIFY changed)
    /// 已配对的 iPhone：每项 {id, name, pairedAt}（pairedAt 是本地日期，如 2026-12-09）
    Q_PROPERTY(QVariantList paired READ paired NOTIFY changed)
    /// 在等本机主人输 PIN 的 iPhone 名字（最近的那次；没有时为空）
    Q_PROPERTY(QString pinAskName READ pinAskName NOTIFY changed)
    /// 正在提交 PIN、等推流进程回报
    Q_PROPERTY(bool pinBusy READ pinBusy NOTIFY pinChanged)
    /// 上次提交 PIN 的结果：成功时“配对成功：名字”，失败时是错误码对应的话；还没提交过为空
    Q_PROPERTY(QString pinMessage READ pinMessage NOTIFY pinChanged)
    /// 上次提交 PIN 成功了
    Q_PROPERTY(bool pinOk READ pinOk NOTIFY pinChanged)
    /// 最近一次读或改出错时给用户看的话，正常时为空
    Q_PROPERTY(QString error READ error NOTIFY changed)
    /// 页面可见时置真：开始每 2 秒重读
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)

  public:
    /// 建好就读一次设置
    explicit HostModel(QObject *parent = nullptr);

    bool loaded() const { return m_loaded; }
    bool allowControl() const { return m_settings.allowControl(); }
    bool noSleepOnPower() const { return m_settings.noSleepOnPower(); }
    bool pauseAirdrop() const { return m_settings.pauseAirdrop(); }
    bool fallbackDesktop() const { return m_settings.fallbackDesktop(); }
    bool fallbackSupported() const { return m_settings.fallbackSupported(); }
    /// 打开兜底前的确认文字（按平台，见 hostmodel.cpp）
    QString fallbackConfirmText() const;
    /// 权限清单，给 PermissionList 用：[{name, granted}]
    QVariantList permissions() const;
    /// 清单里每项都已授权（清单为空也算）
    bool permissionsOk() const;
    /// 推流端口被别的程序占着、或推流程序反复起不来时给本机主人看的一句话（需求 003）；正常时为空
    QString hostProblem() const;
    QString error() const { return m_error.isEmpty() ? m_loadError : m_error; }
    /// 已配对的 iPhone，给 PairingPinBox 用
    QVariantList paired() const;
    /// 在等输 PIN 的 iPhone 名字
    QString pinAskName() const;
    bool pinBusy() const { return m_pinBusy; }
    QString pinMessage() const { return m_pinMessage; }
    bool pinOk() const { return m_pinOk; }
    bool active() const { return m_poll.isActive(); }
    /// 开始或停止每 2 秒重读；开始时先读一次
    void setActive(bool on);

    /// 拨「允许被控」：改完立刻生效（组网服务调整防睡眠、防火墙，别人的列表随即更新）
    Q_INVOKABLE void setAllowControl(bool on);
    /// 拨「接着电源时不睡眠」
    Q_INVOKABLE void setNoSleepOnPower(bool on);
    /// 拨「远程时暂停隔空投送」：正在远程时也当场生效（组网服务随即停掉或还回 Mac 的 awdl0）
    Q_INVOKABLE void setPauseAirdrop(bool on);
    /// 拨「兜底远程桌面」：打开前页面先给 fallbackConfirmText 让用户确认；组网服务随即开系统远程桌面、改防火墙
    Q_INVOKABLE void setFallbackDesktop(bool on);
    /// 点某项权限的“去授权”：Mac 打开系统设置对应的隐私页；Win 防火墙让组网服务重建规则
    Q_INVOKABLE void grant(const QString &name);
    /// 重读设置
    Q_INVOKABLE void refresh();
    /// 提交 iPhone 上显示的 4 位 PIN（危险操作，组网服务只接受控制台会话里的主界面）。结果在 pinMessage
    Q_INVOKABLE void submitPin(const QString &pin);
    /// 取消一部 iPhone 的配对（页面先让用户确认）
    Q_INVOKABLE void unpair(const QString &id);
    /// 清掉上次提交 PIN 的结果（用户改了输入框）
    Q_INVOKABLE void clearPinMessage();

  signals:
    /// 设置、权限或出错信息变了
    void changed();
    /// active 变了
    void activeChanged();
    /// PIN 提交状态或结果变了
    void pinChanged();

  private:
    /// 换上组网服务回来的设置，有变化才发 changed
    void update(const pb::Settings &next);

    pb::Settings m_settings;
    bool m_loaded = false;
    QString m_error;  // 上一次改设置没成的原因：留到下次改或重新打开页面，每 2 秒一次的重读不清它
    QString m_loadError;  // 读不到设置；读到了就清
    QTimer m_poll;
    bool m_pinBusy = false;
    bool m_pinOk = false;
    QString m_pinMessage;
  };

}  // namespace meridiandesk::app
