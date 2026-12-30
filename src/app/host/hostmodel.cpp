// 本机设置视图模型的实现（hostmodel.h）。
#include "hostmodel.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QRegularExpression>
#include <QDesktopServices>
#include <QUrl>

namespace meridiandesk::app {

  namespace {
    constexpr int pollMs = 2000;  // 授权后多快看到“已授权”：推流进程也是 2 秒自查一次（hostctl.ReportPermissions）

    QString tr(const char *s) {
      return QCoreApplication::translate("host", s);
    }

    /// Mac 系统设置里对应的隐私页。授权对象是推流进程（meridiandesk-host），用户在列表里打开它的开关。
    QUrl macPrivacyPane(const QString &name) {
      if (name == QStringLiteral("屏幕录制")) {
        return QUrl("x-apple.systempreferences:com.apple.preference.security?Privacy_ScreenCapture");
      }
      if (name == QStringLiteral("辅助功能")) {
        return QUrl("x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility");
      }
      return {};
    }
  }  // namespace

  HostModel::HostModel(QObject *parent):
      QObject(parent) {
    m_poll.setInterval(pollMs);
    connect(&m_poll, &QTimer::timeout, this, &HostModel::refresh);
    refresh();
  }

  QVariantList HostModel::permissions() const {
    QVariantList out;
    for (const pb::Permission &p : m_settings.permissions()) {
      out.append(QVariantMap {{"name", p.name()}, {"granted", p.granted()}});
    }
    return out;
  }

  QString HostModel::hostProblem() const {
    // 2026-12-12 用户 Mac 上另装的 Sunshine 占着推流端口，向导却只显示“缺少权限”：推流进程起不来就回报不了权限
    const QString why = m_settings.hostProblem();
    if (why == QStringLiteral("port_busy")) {
      return tr("推流端口被别的程序占着，多半是另装的 Sunshine。退出它后会自动恢复。");
    }
    if (why == QStringLiteral("down")) {
      return tr("推流程序反复启动失败，已停止自动重启。可以重启电脑后再试。");
    }
    return {};
  }

  bool HostModel::permissionsOk() const {
    for (const pb::Permission &p : m_settings.permissions()) {
      if (!p.granted()) {
        return false;
      }
    }
    return true;
  }

  void HostModel::setActive(bool on) {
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

  void HostModel::refresh() {
    whenDone(ipc().GetSettings(pb::Empty()), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      if (!status.isOk()) {
        m_loadError = tr("连不上本机的Meridian Desk服务，正在重试");
        emit changed();
        return;
      }
      if (auto s = reply->read<pb::Settings>()) {
        if (m_loaded && m_loadError.isEmpty() && *s == m_settings) {
          return;  // 没变就不通知：每 2 秒一次的通知会让本机设置页的权限、配对列表整个重建，动画跟着顿一下
        }
        m_loadError.clear();
        m_loaded = true;
        m_settings = *s;
        emit changed();
      }
    });
  }

  QVariantList HostModel::paired() const {
    QVariantList out;
    for (const pb::PairedPhone &p : m_settings.paired()) {
      const QDateTime at = QDateTime::fromString(p.pairedAt(), Qt::ISODate);
      out.append(QVariantMap {{"id", p.id_proto()}, {"name", p.name()}, {"pairedAt", at.toLocalTime().date().toString(Qt::ISODate)}});
    }
    return out;
  }

  QString HostModel::pinAskName() const {
    const auto asks = m_settings.pinAsks();
    return asks.isEmpty() ? QString() : asks.last().clientName();
  }

  void HostModel::submitPin(const QString &pin) {
    if (m_pinBusy) {
      return;
    }
    static const QRegularExpression fourDigits(QStringLiteral(R"(^\d{4}$)"));
    if (!fourDigits.match(pin).hasMatch()) {
      m_pinOk = false;
      m_pinMessage = tr("PIN 是 4 位数字，看 iPhone 上显示的那串。");  // 原型 #pinMsg 的文字
      emit pinChanged();
      return;
    }
    pb::PinMessage m;
    m.setPin(pin);
    const auto asks = m_settings.pinAsks();
    const QString name = asks.isEmpty() ? QString() : asks.last().clientName();
    if (!asks.isEmpty()) {
      m.setPairingId(asks.last().pairingId());  // 设置页显示的就是这一次；两部同时配对时不会串用（hostctl 配对编号）
    }
    m_pinBusy = true;
    m_pinMessage.clear();
    emit pinChanged();
    whenDone(ipc().SubmitPairingPin(m), this, [this, name](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = status.isOk() ? reply->read<pb::Result>() : std::nullopt;
      m_pinBusy = false;
      m_pinOk = r && r->code().isEmpty();
      m_pinMessage = !r ? tr("连不上本机的Meridian Desk服务，PIN 没交上")
                   : m_pinOk ? tr("配对成功：%1").arg(name)
                   : r->code() == QStringLiteral("PIN_WRONG")
                     ? tr("%1。看清 iPhone 上的 4 位数字再输一次；iPhone 上的 PIN 过期了就在 Moonlight 里重新添加。").arg(codeText(r->code(), r->detail()))
                     : codeText(r->code(), r->detail());
      emit pinChanged();
      refresh();
    });
  }

  void HostModel::clearPinMessage() {
    if (!m_pinMessage.isEmpty()) {
      m_pinMessage.clear();
      emit pinChanged();
    }
  }

  void HostModel::unpair(const QString &id) {
    pb::PairedRef ref;
    ref.setId_proto(id);
    whenDone(ipc().Unpair(ref), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = status.isOk() ? reply->read<pb::Result>() : std::nullopt;
      if (!r || !r->code().isEmpty()) {
        m_error = r ? codeText(r->code(), r->detail()) : tr("连不上本机的Meridian Desk服务，配对没取消");
        emit changed();
      }
      refresh();
    });
  }

  void HostModel::update(const pb::Settings &next) {
    m_settings = next;  // 先按用户点的显示，开关不回弹；组网服务回了再以它为准
    m_error.clear();
    emit changed();
    whenDone(ipc().UpdateSettings(next), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = status.isOk() ? reply->read<pb::Result>() : std::nullopt;
      if (!r || !r->code().isEmpty()) {
        m_error = r ? codeText(r->code(), r->detail()) : tr("连不上本机的Meridian Desk服务，设置没改成");
        emit changed();
      }
      refresh();
    });
  }

  void HostModel::setAllowControl(bool on) {
    pb::Settings next = m_settings;
    next.setAllowControl(on);
    update(next);
  }

  void HostModel::setNoSleepOnPower(bool on) {
    pb::Settings next = m_settings;
    next.setNoSleepOnPower(on);
    update(next);
  }

  void HostModel::setPauseAirdrop(bool on) {
    pb::Settings next = m_settings;
    next.setPauseAirdrop(on);
    update(next);
  }

  void HostModel::setFallbackDesktop(bool on) {
    pb::Settings next = m_settings;
    next.setFallbackDesktop(on);
    update(next);
  }

  // 文字和 src/protocol/errors.md「检查器说明」的 fallback_confirm_win / fallback_confirm_mac 对应；改文字先改那张表
  QString HostModel::fallbackConfirmText() const {
#ifdef Q_OS_MACOS
    return tr("开启后，你自己的其他电脑能用屏幕共享连到这台电脑，连的时候要输入这台电脑的系统账号密码。分享给别人的不能用。"
              "还要在“系统设置 → 通用 → 共享”里打开“屏幕共享”");
#else
    return tr("开启后，你自己的其他电脑能用系统远程桌面连到这台电脑，连的时候要输入这台电脑的系统账号密码，账号没设密码就连不上。"
              "分享给别人的不能用");
#endif
  }

  void HostModel::grant(const QString &name) {
    QUrl pane = macPrivacyPane(name);
    if (!pane.isEmpty()) {
      QDesktopServices::openUrl(pane);
      return;
    }
    // Win 的防火墙规则由组网服务建（SYSTEM 身份），用户没有可点的地方；重新提交一次设置让它重建，建不成就仍显示“去授权”
    update(m_settings);
  }

}  // namespace meridiandesk::app
