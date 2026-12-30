// 分享管理页视图模型的实现（sharemodel.h）。“怎么进来的”文字和 src/protocol/errors.md「分享管理」的 how_* 逐条对应。
#include "sharemodel.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QUrl>

#include "../ipc/ipcclient.h"

namespace meridiandesk::app {

  namespace {
    constexpr int pollMs = 5000;  // 收回分享后 10 秒内页面要看得出来（R-006 第 4 条），5 秒一读够了

    QString tr(const char *s) {
      return QCoreApplication::translate("share", s);
    }

    QString howText(const QString &how) {
      if (how == QStringLiteral("own")) return tr("本人的电脑");
      if (how == QStringLiteral("always")) return tr("总是允许");
      if (how == QStringLiteral("phone")) return tr("已配对的 iPhone");
      return tr("你点了允许");
    }
  }  // namespace

  ShareModel::ShareModel(QObject *parent):
      QObject(parent) {
    m_poll.setInterval(pollMs);
    connect(&m_poll, &QTimer::timeout, this, &ShareModel::refresh);
  }

  void ShareModel::setActive(bool on) {
    if (on == m_poll.isActive()) {
      return;
    }
    if (on) {
      m_error.clear();
      refresh();
      m_poll.start();
    } else {
      m_poll.stop();
    }
    emit activeChanged();
  }

  void ShareModel::refresh() {
    whenDone(ipc().GetShares(pb::Empty()), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto s = status.isOk() ? reply->read<pb::Shares>() : std::nullopt;
      if (!s) {
        m_loadError = codeText(QStringLiteral("UNAVAILABLE"), {});
        emit changed();
        return;
      }
      m_shares.clear();
      for (const pb::Share &x : s->shares()) {
        m_shares.append(QVariantMap {{"personId", x.personId()}, {"name", x.displayName()},
                                     {"initial", x.displayName().left(1).toUpper()}, {"always", x.alwaysAllow()}});
      }
      const QDateTime now = QDateTime::currentDateTime();
      m_history.clear();
      for (const pb::HistoryEntry &h : s->history()) {
        m_history.append(QVariantMap {{"when", formatWhen(h.at(), now)}, {"who", h.who()}, {"from", h.fromDevice()},
                                      {"duration", formatDuration(h.seconds())}, {"how", howText(h.how())}});
      }
      takeDirect(s->direct());
      m_loaded = true;
      m_loadError.clear();
      emit changed();
    });
  }

  void ShareModel::takeDirect(const pb::DirectInfo &d) {
    QString problem;
    if (d.hasResult() && !d.result().code().isEmpty()) {
      problem = codeText(d.result().code(), {});  // 打开被拒（不在电脑前、正被控制）
    } else if (!d.problem().isEmpty()) {
      problem = codeText(d.problem(), {});
    }
    m_direct = QVariantMap {{"on", d.on()}, {"code", d.connectCode()}, {"pin", d.pin()}, {"address", d.address()}, {"problem", problem}};
    m_directPeople.clear();
    for (const pb::Share &p : d.people()) {
      m_directPeople.append(QVariantMap {{"personId", p.personId()}, {"name", p.displayName()}});
    }
  }

  void ShareModel::setDirect(bool on) {
    pb::DirectSwitch m;
    m.setOn(on);
    whenDone(ipc().SetDirect(m), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto d = status.isOk() ? reply->read<pb::DirectInfo>() : std::nullopt;
      if (d) {
        m_error.clear();
        takeDirect(*d);
      } else {
        m_error = codeText(QStringLiteral("UNAVAILABLE"), {});
      }
      emit changed();  // 被拒时开关要弹回去：QML 按 direct.on 重画
    });
  }

  void ShareModel::newDirectPin() {
    pb::DirectSwitch m;
    m.setNewPin(true);
    whenDone(ipc().SetDirect(m), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      if (auto d = status.isOk() ? reply->read<pb::DirectInfo>() : std::nullopt) {
        takeDirect(*d);
        emit changed();
      }
    });
  }

  void ShareModel::copy(const QString &text) {
    QGuiApplication::clipboard()->setText(text);  // 内容不进日志
  }

  void ShareModel::setAlwaysAllow(const QString &personId, bool on) {
    pb::AlwaysAllowMessage m;
    m.setPersonId(personId);
    m.setOn(on);
    whenDone(ipc().SetAlwaysAllow(m), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = status.isOk() ? reply->read<pb::Result>() : std::nullopt;
      m_error = !r ? codeText(QStringLiteral("UNAVAILABLE"), {}) : r->code().isEmpty() ? QString() : codeText(r->code(), r->detail());
      emit changed();  // 失败时开关要弹回去：QML 按 shares 重画
      refresh();
    });
  }

  void ShareModel::openSharePage() {
    whenDone(ipc().SharePageUrl(pb::Empty()), this, [](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto u = status.isOk() ? reply->read<pb::UrlReply>() : std::nullopt;
      if (u && u->url().startsWith(QStringLiteral("https://"))) {
        QDesktopServices::openUrl(QUrl(u->url()));
      }
    });
  }

  QString ShareModel::formatWhen(const QString &rfc3339, const QDateTime &now) {
    const QDateTime t = QDateTime::fromString(rfc3339, Qt::ISODate).toLocalTime();
    if (!t.isValid()) {
      return rfc3339;
    }
    const qint64 days = t.date().daysTo(now.date());
    const QString hm = t.toString(QStringLiteral("HH:mm"));
    if (days == 0) return tr("今天 %1").arg(hm);
    if (days == 1) return tr("昨天 %1").arg(hm);
    if (t.date().year() == now.date().year()) {
      return tr("%1 月 %2 日 %3").arg(t.date().month()).arg(t.date().day()).arg(hm);
    }
    return tr("%1 年 %2 月 %3 日 %4").arg(t.date().year()).arg(t.date().month()).arg(t.date().day()).arg(hm);
  }

  QString ShareModel::formatDuration(uint seconds) {
    const uint minutes = seconds / 60;
    if (minutes == 0) return tr("不到 1 分钟");
    if (minutes < 60) return tr("%1 分钟").arg(minutes);
    if (minutes % 60 == 0) return tr("%1 小时").arg(minutes / 60);
    return tr("%1 小时 %2 分钟").arg(minutes / 60).arg(minutes % 60);
  }

}  // namespace meridiandesk::app
