// 设备列表的视图模型（design.md 3b「视图模型」DevicesModel；R-002 看到设备、R-004 状态标签）。
// 订阅 ipc.WatchDevices：组网服务每次有变化就推整张列表，这里整表替换；流断了 1 秒后重订，期间保留旧列表并标“连不上组网服务”。
#pragma once

#include <QAbstractListModel>

#include "../ipc/ipcclient.h"

namespace onedesk::app {

  /// 给 QML DevicesPage 用的设备列表，一行一台设备（ipc.Device）。
  class DevicesModel: public QAbstractListModel {
    Q_OBJECT
    /// 加载状态：还没收到第一张列表、已有列表、连不上组网服务
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)

  public:
    /// 列表的加载状态（原型的加载 / 正常 / 出错三态）
    enum Status { Loading, Ready, Unreachable };
    Q_ENUM(Status)

    /// 每行暴露给 QML 的字段
    enum Role {
      DeviceIdRole = Qt::UserRole + 1,
      NameRole,
      OsDisplayRole,
      OsRole,
      OnlineRole,
      LabelRole,
      StatusTextRole,
      StatusKindRole,
      CanConnectRole,
      IsSelfRole,
    };

    /// 建好就开始订阅
    explicit DevicesModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// 当前加载状态
    Status status() const { return m_status; }

  signals:
    /// 加载状态变了
    void statusChanged();

  private:
    /// 订阅 WatchDevices；流断了 1 秒后重订
    void subscribe();
    /// 改加载状态，变了才发信号
    void setStatus(Status s);

    QList<pb::Device> m_devices;
    Status m_status = Loading;
    std::unique_ptr<QGrpcServerStream> m_stream;
  };

  /// 一行的状态文字（src/protocol/errors.md「状态标签」）
  QString deviceStatusText(const pb::Device &d);

  /// 一行状态的颜色类别：direct 绿、relay 橙、busy 蓝、error 红、neutral 灰（design-system「颜色只表示状态」）
  QString deviceStatusKind(const pb::Device &d);

}  // namespace onedesk::app
