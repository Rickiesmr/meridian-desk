// 本机设置的视图模型（design.md 3b「视图模型」HostModel；R-003 允许被控与权限引导、R-016 防睡眠）。
// 读改组网服务的设置（ipc.GetSettings / UpdateSettings）。页面开着时每 2 秒重读一次：用户在系统设置里授了权，
// 推流进程回报给组网服务（hostctl.ReportPermissions），这里不用重启软件就能看到“已授权”（R-003）。
// 配对 iPhone、账号、关于、更新随 K-11、K-12 加进来。
#pragma once

#include <QObject>
#include <QTimer>
#include <QVariantList>

#include "../ipc/ipcclient.h"

namespace onedesk::app {

  /// 给 QML HostSettingsPage、WizardPage 用的本机设置。
  class HostModel: public QObject {
    Q_OBJECT
    /// 已经从组网服务读到过设置
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    /// 「允许被控」
    Q_PROPERTY(bool allowControl READ allowControl NOTIFY changed)
    /// 「接着电源时不睡眠」
    Q_PROPERTY(bool noSleepOnPower READ noSleepOnPower NOTIFY changed)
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
    bool fallbackDesktop() const { return m_settings.fallbackDesktop(); }
    bool fallbackSupported() const { return m_settings.fallbackSupported(); }
    /// 打开兜底前的确认文字（按平台，见 hostmodel.cpp）
    QString fallbackConfirmText() const;
    /// 权限清单，给 PermissionList 用：[{name, granted}]
    QVariantList permissions() const;
    /// 清单里每项都已授权（清单为空也算）
    bool permissionsOk() const;
    QString error() const { return m_error; }
    bool active() const { return m_poll.isActive(); }
    /// 开始或停止每 2 秒重读；开始时先读一次
    void setActive(bool on);

    /// 拨「允许被控」：改完立刻生效（组网服务调整防睡眠、防火墙，别人的列表随即更新）
    Q_INVOKABLE void setAllowControl(bool on);
    /// 拨「接着电源时不睡眠」
    Q_INVOKABLE void setNoSleepOnPower(bool on);
    /// 拨「兜底远程桌面」：打开前页面先给 fallbackConfirmText 让用户确认；组网服务随即开系统远程桌面、改防火墙
    Q_INVOKABLE void setFallbackDesktop(bool on);
    /// 点某项权限的“去授权”：Mac 打开系统设置对应的隐私页；Win 防火墙让组网服务重建规则
    Q_INVOKABLE void grant(const QString &name);
    /// 重读设置
    Q_INVOKABLE void refresh();

  signals:
    /// 设置、权限或出错信息变了
    void changed();
    /// active 变了
    void activeChanged();

  private:
    /// 换上组网服务回来的设置，有变化才发 changed
    void update(const pb::Settings &next);

    pb::Settings m_settings;
    bool m_loaded = false;
    QString m_error;
    QTimer m_poll;
  };

}  // namespace onedesk::app
