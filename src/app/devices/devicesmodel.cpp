// 设备列表视图模型的实现（devicesmodel.h）。界面文字和 src/protocol/errors.md 逐条对应，改文字先改那张表；
// 验收驱动层 tests/acceptance/driver.py 的 _detail_lines 按同一张表读，两边说的是同一句话。
#include "devicesmodel.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QProcess>
#include <QTimer>
#include <QUrl>

namespace meridiandesk::app {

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
    m_retry.setSingleShot(true);
    m_retry.setInterval(resubscribeMs);
    connect(&m_retry, &QTimer::timeout, this, &DevicesModel::subscribe);
    subscribe();
  }

  void DevicesModel::retryLocal() {
    if (!m_retry.isActive()) return;
    m_retry.stop();
    subscribe();
  }

  void DevicesModel::openDiagnostics() const {
#ifdef Q_OS_WIN
    const QString root = qEnvironmentVariable("ProgramData");
#else
    const QString root = QStringLiteral("/Library/Application Support");
#endif
    if (root.isEmpty()) return;
    QDesktopServices::openUrl(QUrl::fromLocalFile(diagnosticsDir(root)));
  }

  QString diagnosticsDir(const QString &root) {
    // 第二个是 0.1.33 以前的目录名：升级时没搬成的话服务还在用它（main.go migrateDir）
    for (const char *name : {"Meridian Desk", "onedesk"}) {
      const QDir logs(QDir(root).filePath(QLatin1String(name) + QStringLiteral("/logs")));
      if (logs.exists()) {
        return logs.absolutePath();
      }
    }
    return QDir(root).absolutePath();
  }

  pb::Device unknownDevice(pb::Device d) {
    d.setLabel(QStringLiteral("unknown"));
    d.setOnline(false);
    d.setCanConnect(false);
    d.setLink(pb::Link());
    d.setDisplays({});
    return d;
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
      if (m_status != Unreachable) {  // 每秒重连一次，只在断开的那一下改
        for (pb::Device &d : m_all) {
          d = unknownDevice(d);
        }
        setStatus(Unreachable);
        refilter();
      }
      m_retry.start();
    });
  }

  void DevicesModel::refilter() {
    QList<pb::Device> next;
    for (const auto &d : m_all) {
      // 本机那一行只在“全部”“我的电脑”里、没搜索时出现：搜别的电脑时它只是挡道
      if (d.isSelf() ? (m_filter != "shared" && m_query.isEmpty()) : matches(d, m_filter, m_query)) {
        next.append(d);
      }
    }
    // 还是那几台、顺序没变（组网服务每 5 秒推一次延迟）：只通知内容变了，不重建行——重建会让列表每次都重放出现动画、
    // 选中的蓝底跳一下
    bool sameRows = next.size() == m_devices.size();
    for (qsizetype i = 0; sameRows && i < next.size(); ++i) {
      sameRows = next.at(i).id_proto() == m_devices.at(i).id_proto() && next.at(i).group() == m_devices.at(i).group();
    }
    if (sameRows) {
      m_devices = next;
      if (!m_devices.isEmpty()) {
        emit dataChanged(index(0), index(static_cast<int>(m_devices.size()) - 1));
      }
    } else {
      beginResetModel();
      m_devices = next;
      endResetModel();
    }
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

  QString DevicesModel::selfName() const {
    for (const auto &d : m_all) {
      if (d.isSelf()) {
        return d.name();
      }
    }
    return {};
  }

  bool DevicesModel::selfBusy() const {
    for (const auto &d : m_all) {
      if (d.isSelf()) {
        return d.label() == "busy";
      }
    }
    return false;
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
      case FormFactorRole:
        return deviceFormFactor(d);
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
      {FormFactorRole, "formFactor"},
    };
  }

  namespace {
    /// 检查器延迟曲线的点（毫秒，旧的在前；组网服务每 5 秒 ping 一次，最多 12 个）
    QVariantList latencySamples(const pb::Device &d) {
      QVariantList out;
      for (const auto ms : d.link().latencySamples()) {
        out.append(static_cast<int>(ms));
      }
      return out;
    }

    /// 一块屏幕能选的显示缩放（见 displayMaps）
    QVariantList scaleSteps(const pb::Display &d) {
      QVariantList out;
      for (const pb::DisplayScale &s : d.scaleSteps()) {
        // Win 报百分比，Mac 报“看起来像”的宽高，各照各的系统设置里那样写（ipc.proto DisplayScale）
        const QString text = s.percent() > 0 ? QStringLiteral("%1%").arg(s.percent())
                                             : QStringLiteral("%1 × %2").arg(s.looksLikeWidth()).arg(s.looksLikeHeight());
        out.append(QVariantMap{{"text", text},
                               {"isCurrent", d.hasScale() && s == d.scale()},
                               {"isRecommended", d.hasRecommendedScale() && s == d.recommendedScale()},
                               {"percent", s.percent()},
                               {"looksLikeWidth", s.looksLikeWidth()},
                               {"looksLikeHeight", s.looksLikeHeight()}});
      }
      return out;
    }
  }  // namespace

  QVariantList displayMaps(const QList<pb::Display> &displays) {
    QVariantList out;
    for (const pb::Display &x : displays) {
      // 名字由那台的组网服务统一取，如“显示器 1（主）”
      out.append(QVariantMap{{"index", static_cast<int>(x.index())}, {"name", x.name()}, {"primary", x.primary()},
                             {"width", static_cast<int>(x.width())}, {"height", static_cast<int>(x.height())},
                             {"scaleSteps", scaleSteps(x)}});
    }
    return out;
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
        {"label", d.label()},
        {"linkKind", !d.online() || d.isSelf() ? QString("none") : d.link().settling() ? QString("linking") : d.link().kind()},
        {"relayName", d.link().relayName()},
        {"latencyMs", static_cast<int>(d.link().latencyMs())},
        {"appVersion", d.appVersion()},
        {"osDisplay", d.osDisplay()},
        {"group", d.group()},
        {"ownerName", d.ownerName()},
        {"formFactor", deviceFormFactor(d)},
        {"isOpen", d.openForControl()},
        {"latencySamples", latencySamples(d)},
        {"detail", deviceDetailLines(d, now)},
        {"relayHelp", relayHelpLines(d)},
        {"displays", displayMaps(d.displays())},
      };
    }
    return {};
  }

  QString DevicesModel::idAt(int row) const {
    return row >= 0 && row < m_devices.size() ? m_devices.at(row).id_proto() : QString();
  }

  bool DevicesModel::begin(const QString &id, const QString &what) {
    if (!m_acting.isEmpty()) {
      return false;
    }
    m_acting = id;
    m_actingWhat = what;
    emit actingChanged();
    return true;
  }

  void DevicesModel::finish(bool ok, const QString &message) {
    m_acting.clear();
    m_actingWhat.clear();
    emit actingChanged();
    emit actionFinished(ok, message);
  }

  void DevicesModel::remoteRestart(const QString &id) {
    if (!begin(id, "restart")) {
      return;
    }
    pb::DeviceRef ref;
    ref.setId_proto(id);
    whenDone(ipc().RemoteRestart(ref), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = reply->read<pb::Result>();
      if (!status.isOk() || !r) {
        finish(false, codeText("UNAVAILABLE"));
      } else if (!r->code().isEmpty()) {
        finish(false, codeText(r->code(), r->detail()));
      } else {
        finish(true, tr("已重启"));
      }
    });
  }

  void DevicesModel::rename(const QString &id, const QString &name) {
    if (!begin(id, "rename")) {
      return;
    }
    pb::RenameDeviceRequest req;
    req.setId_proto(id);
    req.setName(name);
    whenDone(ipc().RenameDevice(req), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = reply->read<pb::Result>();
      if (!status.isOk() || !r) {
        finish(false, codeText("UNAVAILABLE"));
      } else if (!r->code().isEmpty()) {
        finish(false, codeText(r->code(), r->detail()));
      } else {
        finish(true, tr("已改名"));
      }
    });
  }

  void DevicesModel::recheck(const QString &id) {
    if (!begin(id, "recheck")) {
      return;
    }
    pb::DeviceRef ref;
    ref.setId_proto(id);
    whenDone(ipc().Recheck(ref), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = reply->read<pb::Result>();
      if (!status.isOk() || !r) {
        finish(false, codeText("UNAVAILABLE"));
      } else if (!r->code().isEmpty()) {
        finish(false, codeText(r->code(), r->detail()));
      } else {
        finish(true, {});  // 新的连接方式随设备列表推回来，不另写一句
      }
    });
  }

  void DevicesModel::fallbackConnect(const QString &id) {
    if (!begin(id, "fallback")) {
      return;
    }
    pb::DeviceRef ref;
    ref.setId_proto(id);
    whenDone(ipc().FallbackPlan(ref), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = reply->read<pb::FallbackPlanReply>();
      if (!status.isOk() || !r) {
        finish(false, codeText("UNAVAILABLE"));
      } else if (!r->code().isEmpty()) {
        finish(false, codeText(r->code()));
      } else {
        bool ok = false;
        const QString message = openFallback(*r, ok);
        finish(ok, message);
      }
    });
  }

  // 文字和 src/protocol/errors.md「检查器说明」表的 fallback_* 几行对应；改文字先改那张表
  QString DevicesModel::openFallback(const pb::FallbackPlanReply &plan, bool &ok) {
    const QString kind = plan.kind();
    const QString addr = plan.address();
    const QString opened = tr("已打开远程桌面：登录时输入那台电脑的系统账号密码");
    ok = true;
    if (kind == "mstsc") {
      // 系统自带的“远程桌面连接”；/v 指定组网地址，用户名密码在它自己的窗口里输，不经过我们（design.md 安全）
      if (QProcess::startDetached("mstsc", {"/v:" + addr})) {
        return opened;
      }
    } else if (kind == "mac_screen_sharing") {
      // vnc:// 链接由系统的“屏幕共享”打开，用 Mac 账号登录
      if (QDesktopServices::openUrl(QUrl("vnc://" + addr))) {
        return opened;
      }
    } else if (kind == "need_windows_app") {
      QDesktopServices::openUrl(QUrl(plan.installUrl()));  // 顺手打开 App Store 页面
      return tr("要先在这台 Mac 上装微软 Windows App，装好后再点一次：%1").arg(plan.installUrl());
    } else if (kind == "builtin_vnc") {
#ifdef MERIDIANDESK_VNC
      // 内置查看器（D-12）：账号密码在它自己的窗口里输
      QString target = addr;
      // 开发时连本机的假屏幕共享（tools/dev/fake_vnc.py）：只在已用 MERIDIANDESK_IPC 连假组网时认 MERIDIANDESK_VNC_ADDR，假组网的 100.64 地址在本机连不到
      if (!qEnvironmentVariableIsEmpty("MERIDIANDESK_IPC") && !qEnvironmentVariableIsEmpty("MERIDIANDESK_VNC_ADDR")) {
        target = qEnvironmentVariable("MERIDIANDESK_VNC_ADDR");
      }
      emit vncRequested(device(m_acting).value("name").toString(), target);
      return tr("已打开屏幕共享窗口：输入那台 Mac 的账号密码登录");
#else
      // 只有 Win 控制 Mac 才会走到这里，Mac 版没编查看器
      return tr("内置查看器还没做好：先用支持 Mac 登录的 VNC 客户端连 %1:5900，输入那台 Mac 的账号密码").arg(addr);
#endif
    } else if (kind == "off" || kind == "unsupported") {
      ok = false;
      return codeText(kind == "off" ? "FALLBACK_OFF" : "FALLBACK_UNSUPPORTED");
    }
    ok = false;
    return tr("没能打开远程桌面程序");
  }

  QString deviceStatusText(const pb::Device &d) {
    const QString &label = d.label();
    if (label == "unknown") {
      return tr("状态未知");
    }
    if (d.isSelf()) {
      // 本机行不用标签（errors.md「状态标签」本机行）
      if (label == "missing_permission") {
        return tr("缺少权限");
      }
      if (label == "busy") {
        return tr("正在被 %1 控制").arg(d.controlledBy()).replace(QStringLiteral("） "), QStringLiteral("）"));  // 全角括号自带空白
      }
      return label == "not_open" ? tr("未开放控制") : tr("可被控");
    }
    if (label == "offline") {
      return tr("离线");
    }
    if (label == "unreachable") {
      return tr("连不上");
    }
    if (label == "controlling_me") {
      return tr("正在控制这台电脑");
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
    if (link.settling()) {
      return tr("正在建立直连");
    }
    if (link.kind() == "relay") {
      return link.latencyMs() ? tr("中继 %1 毫秒").arg(link.latencyMs()) : tr("中继");
    }
    return {};
  }

  // 颜色照原型 kindOf()：本机可被控绿、本机缺权限和等待登录橙（要人去做点什么，但不是坏了）
  QString deviceStatusKind(const pb::Device &d) {
    const QString &label = d.label();
    if (label == "unknown") {
      return "neutral";
    }
    if (d.isSelf()) {
      return label == "missing_permission" ? "warn" : label == "not_open" ? "neutral" : label == "busy" ? "busy" : "ok";
    }
    if (label == "waiting_login" || label == "unreachable") {
      return "warn";
    }
    if (label == "busy" || label == "controlling_me") {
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
        return d.link().settling() ? "linking" : "relay";
      }
    }
    return "neutral";
  }

  QString deviceFormFactor(const pb::Device &d) {
    const QString &f = d.formFactor();
    if (f == "laptop" || f == "mini" || f == "imac") {
      return f;
    }
    return "desktop";  // 旧版本不报形态、或报了界面画不出的：按台式机画（ipc.proto Device.form_factor）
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
    if (label == "unreachable") {
      lines << tr("那台电脑开着，但它的 Meridian Desk 没有回应。常见原因：它的 Meridian Desk 没在运行；或者它是 Mac，同时开着官方 Tailscale，而 Meridian Desk 还没更新到最新版");
    }
    if (label == "host_abnormal") {
      lines << tr("那台电脑的推流服务反复退出，已停止自动重启。点“远程重启软件”再试一次；还不行要到那台电脑前看看");
    }
    if (label == "version_too_old") {
      lines << (d.upgradeSelf() ? tr("本机需要升级：在设置里检查更新") : tr("那台电脑上的Meridian Desk需要升级：在那台电脑的设置里检查更新"));
    }
    return lines;
  }

  QStringList relayHelpLines(const pb::Device &d) {
    if (!d.online() || d.link().kind() != "relay" || d.link().settling()) {
      return {};
    }
    QStringList lines;
    if (!d.link().reason().isEmpty()) {
      lines << d.link().reason();
    }
    lines << tr("两边的防火墙都要放行 UDP 41641：Meridian Desk已在本机加了规则，路由器或公司防火墙可能还挡着")
          << tr("路由器打开 UPnP 或 NAT-PMP，或者让两边都用上 IPv6，直连更容易打通")
          << tr("公司、学校、酒店的网络常常只能走中继：换个网络（比如手机热点）后点“重新检测”");
    return lines;
  }

}  // namespace meridiandesk::app
