// 分享管理页的视图模型（R-006，K-06；design.md 3b「视图模型」ShareModel、「K-06 设计补充」）。
// 读 ipc.GetShares：这台电脑分享给了谁（来自组网状态，不存 Tailscale API 密钥，D-S2-6）、每人的“总是允许”、最近的连接记录。
// 分享和收回都在 Tailscale 后台做（ipc.SharePageUrl 给出本机那一页），软件只管“总是允许”开关。
// 页面显示期间每 5 秒重读一次：对方接受分享、收回分享都在后台发生，这里没有推送。
// 公网直连（R-036）也在这一页：开关、连接码、PIN（复制、换一个）、开不起来的原因、经它勾过总是允许的人（可取消）。
#pragma once

#include <QDateTime>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "../ipc/ipcclient.h"

namespace meridiandesk::app {

  /// 给 QML SharePage：分享名单、总是允许开关、连接记录。
  class ShareModel: public QObject {
    Q_OBJECT
    /// 页面在显示（显示时轮询，不显示时停）
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    /// 读到过一次
    Q_PROPERTY(bool loaded READ loaded NOTIFY changed)
    /// 读失败时给人看的话；成功时为空
    Q_PROPERTY(QString error READ error NOTIFY changed)
    /// 分享给的人：[{personId, name, initial, always}]，按名字排好
    Q_PROPERTY(QVariantList shares READ shares NOTIFY changed)
    /// 最近谁连过，新的在前：[{when, who, from, duration, how}]，都是排好版的文字
    Q_PROPERTY(QVariantList history READ history NOTIFY changed)
    /// 公网直连：{on, code, pin, address, problem}；problem 是开不起来的原因（界面文字），正常为空
    Q_PROPERTY(QVariantMap direct READ direct NOTIFY changed)
    /// 经公网直连来、勾过“总是允许”的人：[{personId, name}]
    Q_PROPERTY(QVariantList directPeople READ directPeople NOTIFY changed)

  public:
    /// 建好先不读：页面显示（active）时才读、才轮询
    explicit ShareModel(QObject *parent = nullptr);

    bool active() const { return m_poll.isActive(); }
    /// 页面显示时开轮询（先读一次），隐藏时停
    void setActive(bool on);
    bool loaded() const { return m_loaded; }
    QString error() const { return m_error.isEmpty() ? m_loadError : m_error; }
    QVariantList shares() const { return m_shares; }
    QVariantList history() const { return m_history; }
    QVariantMap direct() const { return m_direct; }
    QVariantList directPeople() const { return m_directPeople; }

    /// 重读
    Q_INVOKABLE void refresh();
    /// 拨了某人的“总是允许”（打开要在这台电脑前、且没被控制，否则 error 里写原因）
    Q_INVOKABLE void setAlwaysAllow(const QString &personId, bool on);
    /// 在浏览器打开 Tailscale 后台本机的分享页（分享、收回都在那里做）
    Q_INVOKABLE void openSharePage();
    /// 拨了「公网直连」开关（打开要在这台电脑前、且没被控制，否则 direct.problem 里写原因）
    Q_INVOKABLE void setDirect(bool on);
    /// PIN 旁边的「换一个」
    Q_INVOKABLE void newDirectPin();
    /// 「复制」：把连接码或 PIN 放进剪贴板
    Q_INVOKABLE void copy(const QString &text);

    /// 连接记录的时间：“今天 09:12”“昨天 20:41”“12 月 5 日 15:02”（本地时区）
    static QString formatWhen(const QString &rfc3339, const QDateTime &now);
    /// 连接记录的时长：“不到 1 分钟”“23 分钟”“1 小时 5 分钟”
    static QString formatDuration(uint seconds);

  signals:
    /// 名单、记录或出错提示变了
    void changed();
    /// active 变了
    void activeChanged();

  private:
    QTimer m_poll;
    bool m_loaded = false;
    QString m_error;  // 上一次操作没成的原因：留到下次操作或重新打开页面，每几秒一次的刷新不清它
    QString m_loadError;  // 读不到名单；读到了就清
    QVariantList m_shares;
    QVariantList m_history;
    QVariantMap m_direct;
    QVariantList m_directPeople;
    /// 按组网服务回的 DirectInfo 更新 direct、directPeople
    void takeDirect(const pb::DirectInfo &d);
  };

}  // namespace meridiandesk::app
