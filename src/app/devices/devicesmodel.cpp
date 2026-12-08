// 设备列表视图模型的实现（devicesmodel.h）。
#include "devicesmodel.h"

#include <QCoreApplication>
#include <QTimer>

namespace onedesk::app {

  namespace {
    constexpr int resubscribeMs = 1000;  // 组网服务重启通常一两秒内回来；太快重订只会刷日志
  }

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
      beginResetModel();
      m_devices = list->devices();
      endResetModel();
      setStatus(Ready);
    });
    connect(stream, &QGrpcServerStream::finished, this, [this](const QGrpcStatus &) {
      setStatus(Unreachable);
      QTimer::singleShot(resubscribeMs, this, [this] { subscribe(); });
    });
  }

  void DevicesModel::setStatus(Status s) {
    if (m_status != s) {
      m_status = s;
      emit statusChanged();
    }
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
    };
  }

  QString deviceStatusText(const pb::Device &d) {
    auto tr = [](const char *s) {
      return QCoreApplication::translate("devices", s);
    };
    const QString &label = d.label();
    if (d.isSelf()) {
      // 本机行不用标签（errors.md「状态标签」最后一行）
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
      return d.upgradeSelf() ? tr("版本过旧，本机需要升级") : tr("版本过旧，那台电脑需要升级");
    }
    if (label == "missing_permission") {
      return tr("缺少权限");
    }
    const pb::Link &link = d.link();
    if (link.kind() == "direct") {
      return tr("直连 %1 毫秒").arg(link.latencyMs());
    }
    if (link.kind() == "relay") {
      return tr("中继 %1 毫秒").arg(link.latencyMs());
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

}  // namespace onedesk::app
