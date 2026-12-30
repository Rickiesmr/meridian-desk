// 设备列表的视图模型（design.md 3b「视图模型」DevicesModel；R-002 看到设备、R-004 分组和状态标签、R-008 连接方式、
// R-011 FileVault 说明、R-017 版本过旧；K-02 加分组过滤、检查器文字和“重新检测”）。
// 订阅 ipc.WatchDevices：组网服务每次有变化就推整张列表，这里整表替换；流断了 1 秒后重订，期间保留旧列表并标“连不上组网服务”。
#pragma once

#include <QAbstractListModel>
#include <QTimer>
#include <QDateTime>
#include <QStringList>
#include <QVariantMap>

#include "../ipc/ipcclient.h"

namespace meridiandesk::app {

  /// 给 QML DevicesPage 用的设备列表，一行一台设备（ipc.Device），按分段控件和搜索框过滤后的结果。
  class DevicesModel: public QAbstractListModel {
    Q_OBJECT
    /// 加载状态：还没收到第一张列表、已有列表、连不上组网服务
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    /// 分段控件：all 全部 / mine 我的电脑 / shared 分享给我的
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    /// 搜索框里的字：电脑名包含它的才显示（不分大小写）
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY filterChanged)
    /// 过滤前一共几台（不算本机），空状态据此区分“还没有别的电脑”和“没搜到”
    Q_PROPERTY(int totalCount READ totalCount NOTIFY revisionChanged)
    /// 列表每变一次加一；检查器绑定它，随列表刷新（device() 不是属性，QML 不会自己重算）
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)
    /// 本机在组网里的名字（侧栏底部“本机”卡片；不受分段和搜索影响），还没读到时为空
    Q_PROPERTY(QString selfName READ selfName NOTIFY revisionChanged)
    /// 本机正被控制
    Q_PROPERTY(bool selfBusy READ selfBusy NOTIFY revisionChanged)
    /// 检查器上正在进行的操作针对哪台设备（那个按钮转圈），没有时为空。一次只做一件：重新检测最多等 10 秒，别的按钮这时不响应
    Q_PROPERTY(QString acting READ acting NOTIFY actingChanged)
    /// 正在进行的是哪个操作：recheck（重新检测）/ restart（远程重启服务）/ fallback（用兜底远程桌面连接）
    Q_PROPERTY(QString actingWhat READ actingWhat NOTIFY actingChanged)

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
      GroupRole,
      SubtitleRole,
      FormFactorRole,
    };

    /// 建好就开始订阅
    explicit DevicesModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// 当前加载状态
    Status status() const { return m_status; }
    /// 当前分段
    QString filter() const { return m_filter; }
    /// 改分段，重新过滤
    void setFilter(const QString &f);
    /// 当前搜索字
    QString query() const { return m_query; }
    /// 改搜索字，重新过滤
    void setQuery(const QString &q);
    /// 过滤前别的电脑台数
    int totalCount() const;
    /// 本机的名字
    QString selfName() const;
    /// 本机正被控制（侧栏本机卡片写“被控中”）
    bool selfBusy() const;
    /// 列表版本
    int revision() const { return m_revision; }
    /// 正在重新检测的设备
    /// 正在远程重启的设备
    QString acting() const { return m_acting; }
    QString actingWhat() const { return m_actingWhat; }

    /// 检查器要的一台设备的全部字段；设备不在列表里时返回空表（QML 据此收起检查器）
    Q_INVOKABLE QVariantMap device(const QString &id) const;
    /// 当前列表第 row 行的设备 id，越界时为空（选中的设备不在列表里时，页面改选第一行）
    Q_INVOKABLE QString idAt(int row) const;
    /// 检查器上的“重新检测”（ipc.Recheck，R-008）：组网服务 ping 一次，新的连接方式随设备列表推回来
    Q_INVOKABLE void recheck(const QString &id);
    /// 检查器上的“远程重启软件”（ipc.RemoteRestart，R-009；2026-12-11 起重启那台电脑上整个 Meridian Desk）；结果用 actionFinished 报
    Q_INVOKABLE void remoteRestart(const QString &id);
    /// 检查器上改名（ipc.RenameDevice，R-027）：改的是组网里的机器名，新名字随设备列表推回来；结果用 actionFinished 报
    Q_INVOKABLE void rename(const QString &id, const QString &name);
    /// 检查器上的“用兜底远程桌面连接”（ipc.FallbackPlan，R-010）：按矩阵调起系统远程桌面、屏幕共享，或说明为什么不能连
    Q_INVOKABLE void fallbackConnect(const QString &id);
    /// 在自动重订前立即再试，仍只保持一个设备订阅。
    Q_INVOKABLE void retryLocal();
    /// 打开本机日志目录，便于排查服务启动失败。
    Q_INVOKABLE void openDiagnostics() const;

  signals:
    /// 加载状态变了
    void statusChanged();
    /// 分段或搜索字变了
    void filterChanged();
    /// 列表内容变了
    void revisionChanged();
    /// 检查器上的操作开始或结束
    void actingChanged();
    /// 操作有结果了：ok 为假时 message 是错误码对应的一句话（红字，如“无权操作”），为真时是说明（“已重启”，可为空）
    void actionFinished(bool ok, const QString &message);
    /// 要打开内置 VNC 查看器（Win 控制 Mac 的兜底，D-12）：name 是那台 Mac 的名字，address 是它的组网地址（开发时可带端口）
    void vncRequested(const QString &name, const QString &address);

  private:
    /// 订阅 WatchDevices；流断了 1 秒后重订
    void subscribe();
    /// 改加载状态，变了才发信号
    void setStatus(Status s);
    /// 按分段和搜索字从全表挑出要显示的行
    void refilter();
    /// 开始一个检查器操作；已有操作在做时返回假（不叠着发）
    bool begin(const QString &id, const QString &what);
    /// 结束当前操作并报结果
    void finish(bool ok, const QString &message);
    /// 按 FallbackPlan 的回复调起程序，返回给用户看的一句话；ok 置为能不能连
    QString openFallback(const pb::FallbackPlanReply &plan, bool &ok);

    QList<pb::Device> m_all;
    QList<pb::Device> m_devices;
    QString m_filter = "all";
    QString m_query;
    QString m_acting;
    QString m_actingWhat;
    int m_revision = 0;
    Status m_status = Loading;
    QTimer m_retry;
    std::unique_ptr<QGrpcServerStream> m_stream;
  };

  /// 本机服务断开后这台电脑的样子：名字、系统、分组还在，在不在线、怎么连都不知道了，所以标 unknown、不能连。
  /// 断开前的“直连 12 毫秒”和能按的「连接」留在屏幕上会骗人（2026-12-14 体验审查，bugfix.md 2026-12-30）
  pb::Device unknownDevice(pb::Device d);

  /// 组网服务写日志的文件夹；root 是放程序数据的目录（ProgramData、/Library/Application Support）。
  /// 目录名和服务的 dataDir（src/svc/cmd/meridiandesk-svc/main.go）一致；都没有时返回 root
  QString diagnosticsDir(const QString &root);

  /// 一行的状态文字（src/protocol/errors.md「状态标签」）
  QString deviceStatusText(const pb::Device &d);

  /// 一行状态的颜色类别：direct 绿、relay 橙、busy 蓝、error 红、neutral 灰（design-system「颜色只表示状态」）
  QString deviceStatusKind(const pb::Device &d);

  /// 电脑形态 desktop / laptop / mini / imac：列表图标和检查器渲染图（原型 ICON、hero）
  QString deviceFormFactor(const pb::Device &d);

  /// 列表第二行：系统，加上“谁分享的”或“几天前在线”
  QString deviceSubtitle(const pb::Device &d, const QDateTime &now);

  /// 检查器状态区标签下面的几行（errors.md「检查器说明」：离线多久、FileVault、本机要升级），不含中继步骤
  QStringList deviceDetailLines(const pb::Device &d, const QDateTime &now);

  /// 中继时的原因和处理步骤（errors.md「检查器说明」relay_step_*）；不是中继时为空
  QStringList relayHelpLines(const pb::Device &d);

  /// 显示器清单给 QML 的样子。设备列表、放行（Grant）、会话中更新（ConnectUpdate.displays）带的是同一种消息，SessionModel 也用它：
  /// [{ index, name, primary, width, height, scaleSteps }]；scaleSteps 是这块屏幕能选的显示缩放（R-044），从小到大：
  /// [{ text, isCurrent, isRecommended, percent, looksLikeWidth, looksLikeHeight }]，text 是“150%”（Win）或“1440 × 900”（Mac），
  /// 后三个是 DisplayScale 里的原数，改缩放时原样发回去。
  QVariantList displayMaps(const QList<pb::Display> &displays);

}  // namespace meridiandesk::app
