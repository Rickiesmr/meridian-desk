// 设备列表视图模型的实现（devicesmodel.h）。界面文字和 src/protocol/errors.md 逐条对应，改文字先改那张表；
// 验收驱动层 tests/acceptance/driver.py 的 _detail_lines 按同一张表读，两边说的是同一句话。
#include "devicesmodel.h"

#include <QCoreApplication>
#include <QTimer>

namespace onedesk::app {

  namespace {
    constexpr int resubscribeMs = 1000;  // 组网服务重启通常一两秒内回来；太快重订只会刷日志

    QString tr(const char *s) {
      return QCoreApplication::translate("devices", s);
    }

    /// 上次在线距今多久：“3 天”“2 小时”“几分钟”（errors.md「检查器说明」last_seen）
    QString ago(const QString &lastSeen, const QDateTime &now) {
      const QDateTime t = QDateTime::fromString(lastSeen, Qt::ISODate);
      if (!t.isValid()) {
        return {};
      }
      const qint64 secs = t.secsTo(now);
      if (secs >= 86400) {
        return tr("%1 天").arg(secs / 86400);
      }
      if (secs >= 3600) {
        return tr("%1 小时").arg(secs / 3600);
      }
      return tr("几分钟");
    }

    bool matches(const pb::Device &d, const QString &filter, const QString &query) {
      if (filter != "all" && d.group() != filter) {
        return false;
      }
      return query.isEmpty() || d.name().contains(query, Qt::CaseInsensitive);
    }
  }  // namespace

  DevicesModel::DevicesModel(QObject *parent):
      QAbstractListModel(parent) {
    subscribe();
  }

  void DevicesModel::subscribe() {
    m_stream = ipc().WatchDevices(pb::Empty());
    auto *stream = m_stream.get();
    connect(stream, &QGrpcServerStream::messageReceived, this, [this, stream] {
      auto list = stream->read<pb::DeviceList>();
      if (!list) {
        return;
      }
      m_all = list->devices();
      refilter();
      setStatus(Ready);
    });
    connect(stream, &QGrpcServerStream::finished, this, [this](const QGrpcStatus &) {
      setStatus(Unreachable);
      QTimer::singleShot(resubscribeMs, this, [this] { subscribe(); });
    });
  }

  void DevicesModel::refilter() {
    beginResetModel();
    m_devices.clear();
    for (const auto &d : m_all) {
      // 本机那一行只在“全部”“我的电脑”里、没搜索时出现：搜别的电脑时它只是挡道
      if (d.isSelf() ? (m_filter != "shared" && m_query.isEmpty()) : matches(d, m_filter, m_query)) {
        m_devices.append(d);
      }
    }
    endResetModel();
    ++m_revision;
    emit revisionChanged();
  }

  void DevicesModel::setStatus(Status s) {
    if (m_status != s) {
      m_status = s;
      emit statusChanged();
    }
  }

  void DevicesModel::setFilter(const QString &f) {
    if (f != m_filter) {
      m_filter = f;
      emit filterChanged();
      refilter();
    }
  }

  void DevicesModel::setQuery(const QString &q) {
    const QString t = q.trimmed();
    if (t != m_query) {
      m_query = t;
      emit filterChanged();
      refilter();
    }
  }

  int DevicesModel::totalCount() const {
    int n = 0;
    for (const auto &d : m_all) {
      n += d.isSelf() ? 0 : 1;
    }
    return n;
  }

  int DevicesModel::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : static_cast<int>(m_devices.size());
  }

  QVariant DevicesModel::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_devices.size()) {
      return {};
    }
    const pb::Device &d = m_devices.at(index.row());
    switch (role) {
      case DeviceIdRole:
        return d.id_proto();
      case NameRole:
        return d.name();
      case OsDisplayRole:
        return d.osDisplay();
      case OsRole:
        return d.os();
      case OnlineRole:
        return d.online();
      case LabelRole:
        return d.label();
      case StatusTextRole:
        return deviceStatusText(d);
      case StatusKindRole:
        return deviceStatusKind(d);
      case CanConnectRole:
        return d.canConnect();
      case IsSelfRole:
        return d.isSelf();
      case GroupRole:
        return d.group();
      case SubtitleRole:
        return deviceSubtitle(d, QDateTime::currentDateTimeUtc());
      default:
        return {};
    }
  }

  QHash<int, QByteArray> DevicesModel::roleNames() const {
    return {
      {DeviceIdRole, "deviceId"},
      {NameRole, "name"},
      {OsDisplayRole, "osDisplay"},
      {OsRole, "os"},
      {OnlineRole, "online"},
      {LabelRole, "label"},
      {StatusTextRole, "statusText"},
      {StatusKindRole, "statusKind"},
      {CanConnectRole, "canConnect"},
      {IsSelfRole, "isSelf"},
      {GroupRole, "group"},
      {SubtitleRole, "subtitle"},
    };
  }

  QVariantMap DevicesModel::device(const QString &id) const {
    // 只找当前列表里显示的：切到别的分段或搜索后，检查器不该还停在看不见的那台上
    for (const auto &d : m_devices) {
      if (d.id_proto() != id) {
        continue;
      }
      const QDateTime now = QDateTime::currentDateTimeUtc();
      return {
        {"id", d.id_proto()},
        {"name", d.name()},
        {"subtitle", deviceSubtitle(d, now)},
        {"os", d.os()},
        {"online", d.online()},
        {"isSelf", d.isSelf()},
        {"canConnect", d.canConnect()},
        // 远程重启只给自己的电脑（对方按用户编号把关，别人的回“无权操作”）；离线的连不上不显示
        {"hostAbnormal", d.label() == "host_abnormal"},
        {"canRestart", !d.isSelf() && d.online() && d.group() == "mine" && d.label() != "version_too_old"},
        {"statusText", deviceStatusText(d)},
        {"statusKind", deviceStatusKind(d)},
        {"linkKind", d.online() && !d.isSelf() ? d.link().kind() : QString("none")},
        {"relayName", d.link().relayName()},
        {"latencyMs", static_cast<int>(d.link().latencyMs())},
        {"appVersion", d.appVersion()},
        {"detail", deviceDetailLines(d, now)},
        {"relayHelp", relayHelpLines(d)},
      };
    }
    return {};
  }

  QString DevicesModel::idAt(int row) const {
    return row >= 0 && row < m_devices.size() ? m_devices.at(row).id_proto() : QString();
  }

  void DevicesModel::remoteRestart(const QString &id) {
    if (!m_restarting.isEmpty()) {
      return;
    }
    m_restarting = id;
    emit restartingChanged();
    pb::DeviceRef ref;
    ref.setId_proto(id);
    whenDone(ipc().RemoteRestart(ref), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      m_restarting.clear();
      emit restartingChanged();
      auto r = reply->read<pb::Result>();
      if (!status.isOk() || !r) {
        emit restartFinished(false, codeText("UNAVAILABLE"));
      } else if (!r->code().isEmpty()) {
        emit restartFinished(false, codeText(r->code(), r->detail()));
      } else {
        emit restartFinished(true, tr("已重启"));
      }
    });
  }

  void DevicesModel::recheck(const QString &id) {
    if (!m_rechecking.isEmpty()) {
      return;  // 一次只测一台：组网服务那边每次最多等 10 秒
    }
    m_rechecking = id;
    emit recheckingChanged();
    pb::DeviceRef ref;
    ref.setId_proto(id);
    whenDone(ipc().Recheck(ref), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      m_rechecking.clear();
      emit recheckingChanged();
      auto r = reply->read<pb::Result>();
      if (!status.isOk() || !r) {
        emit recheckFailed(codeText("UNAVAILABLE"));
      } else if (!r->code().isEmpty()) {
        emit recheckFailed(codeText(r->code(), r->detail()));
      }
    });
  }

  QString deviceStatusText(const pb::Device &d) {
    const QString &label = d.label();
    if (d.isSelf()) {
      // 本机行不用标签（errors.md「状态标签」本机行）
      if (label == "missing_permission") {
        return tr("缺少权限");
      }
      return label == "not_open" ? tr("未开放控制") : tr("可被控");
    }
    if (label == "offline") {
      return tr("离线");
    }
    if (label == "not_open") {
      return tr("未开放控制");
    }
    if (label == "busy") {
      return tr("正在被 %1 控制").arg(d.controlledBy());
    }
    if (label == "waiting_login") {
      return tr("等待本机登录");
    }
    if (label == "host_abnormal") {
      return tr("推流服务异常");
    }
    if (label == "version_too_old") {
      return tr("版本过旧，需升级到 ≥ %1").arg(d.minAppVersion());
    }
    if (label == "missing_permission") {
      return tr("缺少权限");
    }
    // 延迟要“重新检测”或开过流才知道；不知道时只写连接方式，不写“0 毫秒”
    const pb::Link &link = d.link();
    if (link.kind() == "direct") {
      return link.latencyMs() ? tr("直连 %1 毫秒").arg(link.latencyMs()) : tr("直连");
    }
    if (link.kind() == "relay") {
      return link.latencyMs() ? tr("中继 %1 毫秒").arg(link.latencyMs()) : tr("中继");
    }
    return {};
  }

  QString deviceStatusKind(const pb::Device &d) {
    const QString &label = d.label();
    if (label == "busy") {
      return "busy";
    }
    if (label == "host_abnormal" || label == "missing_permission" || label == "version_too_old") {
      return "error";
    }
    if (label.isEmpty() && !d.isSelf()) {
      if (d.link().kind() == "direct") {
        return "direct";
      }
      if (d.link().kind() == "relay") {
        return "relay";
      }
    }
    return "neutral";
  }

  QString deviceSubtitle(const pb::Device &d, const QDateTime &now) {
    QString s = d.osDisplay();
    if (d.group() == "shared" && !d.ownerName().isEmpty()) {
      s = tr("%1，%2 分享").arg(s, d.ownerName());
    }
    if (d.label() == "offline" && !d.lastSeen().isEmpty()) {
      s = tr("%1，%2前在线").arg(s, ago(d.lastSeen(), now));
    }
    return s;
  }

  QStringList deviceDetailLines(const pb::Device &d, const QDateTime &now) {
    QStringList lines;
    const QString &label = d.label();
    if (label == "offline" && !d.lastSeen().isEmpty()) {
      lines << tr("%1前在线").arg(ago(d.lastSeen(), now));
      if (d.os() == "mac" && d.filevault()) {
        lines << tr("开了 FileVault 的 Mac 重启后需要本机解锁，解锁后会自动上线");
      }
    }
    if (label == "host_abnormal") {
      lines << tr("那台电脑的推流服务反复退出，已停止自动重启。点“远程重启服务”再试一次；还不行要到那台电脑前看看");
    }
    if (label == "version_too_old") {
      lines << (d.upgradeSelf() ? tr("本机需要升级：在设置里检查更新") : tr("那台电脑上的一体远控需要升级：在那台电脑的设置里检查更新"));
    }
    return lines;
  }

  QStringList relayHelpLines(const pb::Device &d) {
    if (!d.online() || d.link().kind() != "relay") {
      return {};
    }
    QStringList lines;
    if (!d.link().reason().isEmpty()) {
      lines << d.link().reason();
    }
    lines << tr("两边的防火墙都要放行 UDP 41641：一体远控已在本机加了规则，路由器或公司防火墙可能还挡着")
          << tr("路由器打开 UPnP 或 NAT-PMP，或者让两边都用上 IPv6，直连更容易打通")
          << tr("公司、学校、酒店的网络常常只能走中继：换个网络（比如手机热点）后点“重新检测”");
    return lines;
  }

}  // namespace onedesk::app
