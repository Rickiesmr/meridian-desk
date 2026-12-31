// 控制端连接视图模型的实现（sessionmodel.h）。
#include "sessionmodel.h"

#include <algorithm>
#include <functional>
#include <memory>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QGuiApplication>
#include <QRect>
#include <QScreen>
#include <QSettings>
#include <QSslCertificate>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>

#include "../devices/devicesmodel.h"
#include "hostinfo.h"
#include "backend/identitymanager.h"
#include "backend/nvcomputer.h"
#include "backend/nvhttp.h"
#include "settings/streamingpreferences.h"

#ifdef Q_OS_WIN
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#endif

namespace meridiandesk::app {

  namespace {

    QString tr(const char *s) {
      return QCoreApplication::translate("session", s);
    }

    /// 握手的结果：成功时 computer 和 app 有效，失败时 error 是给用户看的话
    struct Prepared {
      NvComputer *computer = nullptr;
      NvApp app;
      QString error;
    };

    /// Grant.stream_endpoint 是 Go 的 net.JoinHostPort 格式：“100.64.0.2:47989”或“[fd7a::1]:47989”
    bool splitEndpoint(const QString &ep, QString &host, quint16 &port) {
      int colon = ep.lastIndexOf(':');
      if (colon <= 0) {
        return false;
      }
      host = ep.left(colon);
      if (host.startsWith('[') && host.endsWith(']')) {
        host = host.mid(1, host.size() - 2);
      }
      bool ok = false;
      port = ep.mid(colon + 1).toUShort(&ok);
      return ok && port != 0;
    }

    /// 在后台线程里和推流进程握手（moonlight 的网络请求是同步的，它自己加电脑时也在线程池里做）。
    /// 先走 HTTP 拿 HTTPS 端口，再走 HTTPS：钉住组网服务给的服务端证书、带本机客户端证书，推流进程按
    /// （证书指纹，组网地址）问组网服务放不放行——放行后这一对一律放行，所以这里不用放行码（machine.go authorize）。
    /// 对方推流进程还没起来时等它（hostinfo.h）：stop 变成 true 不再等，开始等时调 onWaiting。
    Prepared prepare(const pb::Grant &g, const std::atomic_bool &stop, const std::function<void()> &onWaiting) {
      Prepared out;
      QString host;
      quint16 port = 0;
      QSslCertificate cert(g.streamServerCertPem().toUtf8(), QSsl::Pem);
      if (!splitEndpoint(g.streamEndpoint(), host, port) || cert.isNull()) {
        out.error = tr("放行信息不完整，请重新连接");
        return out;
      }
      try {
        NvHTTP http(NvAddress(host, port), 0, cert, true);
        QString info = waitServerInfo(http, stop, onWaiting);
        http.setHttpsPort(NvHTTP::getXmlString(info, "HttpsPort").toUShort());
        info = http.getServerInfo(NvHTTP::NVLL_VERBOSE);
        auto computer = std::make_unique<NvComputer>(http, info);
        if (computer->pairState != NvComputer::PS_PAIRED) {
          // 服务端没认出我们的客户端证书：多半是证书指纹没对上或组网地址变了
          out.error = tr("那台电脑没有认出这台电脑，请重新连接");
          return out;
        }
        computer->appList = http.getAppList();
        if (computer->appList.isEmpty()) {
          out.error = tr("那台电脑的推流服务没有可用的桌面");
          return out;
        }
        out.app = computer->appList.first();
        for (const NvApp &a : computer->appList) {
          if (a.name == "Desktop") {  // Sunshine 默认应用里的“整个桌面”
            out.app = a;
          }
        }
        computer->meridiandeskGrant = g.grantToken();  // 开流（/launch、/resume）时带上，补丁 client-skip-pin
        out.computer = computer.release();
      } catch (const GfeHttpResponseException &e) {
        out.error = tr("推流服务拒绝了连接（%1）").arg(e.toQString());
      } catch (const QtNetworkReplyException &e) {
        out.error = tr("连不上那台电脑的推流服务（%1）").arg(e.toQString());
      }
      return out;
    }

  }  // namespace

  QString clientCertSha256() {
    QSslCertificate cert(IdentityManager::get()->getCertificate(), QSsl::Pem);
    return QString::fromLatin1(QCryptographicHash::hash(cert.toDer(), QCryptographicHash::Sha256).toHex());
  }

  SessionModel::SessionModel(QObject *parent):
      QObject(parent) {
    // 不在“正在打开画面”了（取消、会话结束、退出程序）就让后台别再等对方：退出时 Qt 要等线程池里的活做完
    const auto stopWaiting = [this] {
      if (m_stopPreparing) {
        *m_stopPreparing = true;
        m_stopPreparing.reset();
      }
      m_hostStarting = false;
    };
    connect(this, &SessionModel::changed, this, [this, stopWaiting] {
      if (m_phase != Preparing) {
        stopWaiting();
      }
    });
    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, stopWaiting);
    connect(&m_rate, &RateLink::changed, this, &SessionModel::liveBitrateChanged);
    connect(&m_clip, &ClipboardSync::truncated, this, [this] { emit notice(codeText("TOO_LARGE")); });
    connect(&m_files, &FileReceiver::received, this, [this](const QString &name, const QString &path, const QString &) {
      emit fileReceived(name, QUrl::fromLocalFile(QFileInfo(path).absolutePath()).toString());
    });
    connect(&m_files, &FileReceiver::failed, this, [this](const QString &name, const QString &) {
      emit notice(tr("「%1」没能存进「下载」：看看磁盘空间").arg(name));
    });
    m_downTick = new QTimer(this);
    m_downTick->setInterval(1000);
    connect(m_downTick, &QTimer::timeout, this, [this] {
      ++m_secondsDown;
      emit changed();
    });
    // 到对方的连接已经通了、重开流却没成（推流进程还没发现旧的断了）：隔一会儿再开
    m_retry = new QTimer(this);
    m_retry->setSingleShot(true);
    m_retry->setInterval(3000);
    connect(m_retry, &QTimer::timeout, this, [this] {
      if (m_reconnecting && !m_session) {
        relaunchStream();
      }
    });
  }

  bool SessionModel::fakeStream() const {
    // 只在已用 MERIDIANDESK_IPC 连假组网（开发、测试构建）时认，发布版正常安装时这两个都不设（同 MERIDIANDESK_VNC_ADDR）
    return !qEnvironmentVariableIsEmpty("MERIDIANDESK_IPC") && qEnvironmentVariable("MERIDIANDESK_FAKE_STREAM") == QLatin1String("1");
  }

  namespace {
    /// 把画质写进 moonlight 的偏好（内存里；存盘另调 save()）
    void applyQuality(const QVariantMap &q) {
      StreamingPreferences *p = StreamingPreferences::get();
      p->width = q.value("width").toInt();
      p->height = q.value("height").toInt();
      p->fps = q.value("fps").toInt();
      p->bitrateKbps = q.value("bitrateKbps").toInt();
    }
  }  // namespace

  namespace {
    const char *const bitrateChosenKey = "meridiandesk/bitrateChosen";
    /// 没动过设置时存着的码率：moonlight 给 1080p60 的默认值（千比特每秒）
    int untouchedBitrate() {
      return StreamingPreferences::getDefaultBitrate(1920, 1080, 60, false);
    }
  }  // namespace

  bool SessionModel::bitrateChosen() const {
    // 0.1.60 以前没记这一项：存着的不是默认值，就是用户拖过滑块
    return QSettings().value(bitrateChosenKey, defaultQuality().value("bitrateKbps").toInt() != untouchedBitrate()).toBool();
  }

  void SessionModel::resetBitrate() {
    const QVariantMap q = defaultQuality();
    setDefaultQuality(q.value("width").toInt(), q.value("height").toInt(), q.value("fps").toInt(), untouchedBitrate());
    QSettings().setValue(bitrateChosenKey, false);  // 放在后面：上一行会当成用户定了 20
    emit changed();
  }

  void SessionModel::setDefaultQuality(int width, int height, int fps, int bitrateKbps) {
    const QVariantMap q{{"width", width}, {"height", height}, {"fps", fps}, {"bitrateKbps", bitrateKbps}};
    if (bitrateKbps != defaultQuality().value("bitrateKbps").toInt()) {
      QSettings().setValue(bitrateChosenKey, true);  // 只改分辨率、帧率时码率原样传回来，不算定过
    }
    if (!m_savedQuality.isEmpty()) {
      // 会话中：偏好里此刻是这次连接的画质，现在存盘会把它存成默认值。记下新默认值，会话结束恢复时再存
      m_savedQuality = q;
      m_saveDefaults = true;
    } else {
      applyQuality(q);
      StreamingPreferences::get()->save();
    }
    emit changed();
  }

  namespace {
    const char *const matchDisplayKey = "meridiandesk/matchDisplay";
  }  // namespace

  bool SessionModel::matchDisplay() const { return QSettings().value(matchDisplayKey, true).toBool(); }

  void SessionModel::setMatchDisplay(bool on) {
    QSettings().setValue(matchDisplayKey, on);
    emit changed();
  }

  void SessionModel::applyNativeQuality() {
    for (const QVariant &v : m_displays) {
      const QVariantMap d = v.toMap();
      const int w = d.value("width").toInt(), h = d.value("height").toInt();
      if (d.value("index").toInt() != m_display || w <= 0 || h <= 0) {
        continue;
      }
      const StreamingPreferences *p = StreamingPreferences::get();
      // 没手动定过时按分辨率推荐的来（2K 60 帧约 40、4K 约 80 兆比特每秒）：分辨率上去了码率不跟，文字边缘照样糊。
      // 手动定过的就是上限，高低都听用户的：原来取较大者，网络差时调低到 10 也照发 80（bugfix.md 2026-12-30）
      const int kbps = bitrateChosen() ? p->bitrateKbps : StreamingPreferences::getDefaultBitrate(w, h, p->fps, false);
      applyQuality({{"width", w}, {"height", h}, {"fps", p->fps}, {"bitrateKbps", kbps}});
      return;
    }
  }

  QVariantMap SessionModel::quality() const {
    const StreamingPreferences *p = StreamingPreferences::get();
    return {{"width", p->width}, {"height", p->height}, {"fps", p->fps}, {"bitrateKbps", p->bitrateKbps}};
  }

  void SessionModel::connectTo(const QString &deviceId, const QString &deviceName, const QVariantMap &device) {
    pb::ConnectRequest req;
    req.setDeviceId(deviceId);
    start(req, deviceName, device, false);
  }

  void SessionModel::followLink(const QVariantMap &device) {
    const QString kind = device.value("linkKind").toString();
    const int latency = device.value("latencyMs").toInt();
    // 那台不在列表里（刚重启、正在重新握手）时是空的或 none：画面还在就留着上一次的，不闪没
    if (kind.isEmpty() || kind == QLatin1String("none") || (kind == m_linkKind && latency == m_latencyMs)) {
      return;
    }
    m_linkKind = kind;
    m_latencyMs = latency;
    emit linkChanged();
  }

  void SessionModel::connectDirect(const QString &code, const QString &pin) {
    pb::ConnectRequest req;
    req.setDirectCode(code.trimmed());
    req.setPin(pin.trimmed());
    start(req, tr("对方的电脑"), {{"linkKind", QStringLiteral("direct")}}, true);  // 公网直连就是直连，不经中继
  }

  void SessionModel::start(const pb::ConnectRequest &request, const QString &deviceName, const QVariantMap &device, bool direct) {
    if (m_phase != Idle && m_phase != Failed) {
      return;
    }
    m_phase = Asking;
    m_endedAfterStream = false;
    m_direct = direct;
    m_deviceName = deviceName;
    m_formFactor = device.value("formFactor").toString();
    m_hostIsMac = device.value("os").toString() == QStringLiteral("mac");
    // Windows 被控端 0.1.41 起认开流请求里的 meridiandesk_cursor=local，不把指针画进画面（Sunshine 补丁 0010 host-local-cursor）。
    // 更旧的照旧画，这边再显示本机指针就是两个；版本不明（连接码直连、没报版本）按旧的算
    m_hostDrawsNoCursor = m_hostIsMac || QVersionNumber::fromString(device.value("appVersion").toString()) >= QVersionNumber(0, 1, 41);
    setDisplays(device.value("displays").toList());
    m_display = primaryDisplay();
    m_scaleBusy = false;  // 上一次连接里没等到答复的不算数（setDisplayScale 按请求编号认）
    m_deviceId = request.deviceId();
    m_linkKind.clear();
    m_latencyMs = 0;
    followLink(device);
    emit linkChanged();  // 新的一次连接，和上次一样也说一声
    m_requestId.clear();
    m_message.clear();
    m_dropped = false;
    stopReconnect();
    m_secondsLeft = 0;
    m_queuePosition = 0;
    emit changed();

    pb::ConnectRequest req = request;
    req.setStreamClientCertSha256(clientCertSha256());
    m_stream = ipc().Connect(req);
    auto *stream = m_stream.get();
    connect(stream, &QGrpcServerStream::messageReceived, this, [this, stream] {
      if (auto u = stream->read<pb::ConnectUpdate>()) {
        onUpdate(*u);
      }
    });
    connect(stream, &QGrpcServerStream::finished, this, [this, stream](const QGrpcStatus &status) {
      if (m_stream.get() != stream) {
        return;
      }
      // 流没带 ended 就断了：组网服务不在了。画面由推流进程那边按 F2 停掉，这里只说明原因。
      if (m_phase == Asking || m_phase == Waiting || m_phase == Preparing) {
        fail(status.isOk() ? codeText("UNAVAILABLE") : codeText("INTERNAL"));
      }
    });
  }

  void SessionModel::setDisplays(const QVariantList &displays) {
    if (displays != m_displays) {
      m_displays = displays;
      emit displaysChanged();
    }
  }

  int SessionModel::primaryDisplay() const {
    for (const QVariant &d : m_displays) {
      if (d.toMap().value("primary").toBool()) {
        return d.toMap().value("index").toInt();
      }
    }
    return 0;
  }

  void SessionModel::followDisplays(const QVariantList &displays) {
    setDisplays(displays);
    // 会话中插拔屏幕，编号不重排（被控端 meridiandesk_host.cpp 的 numbered）：编号还在，看的就还是那块。
    // 清单空着是对方一时读不出，切过去的那块不能丢
    const auto watched = [this](const QVariant &d) { return d.toMap().value("index").toInt() == m_display; };
    if (displays.isEmpty() || std::any_of(displays.begin(), displays.end(), watched)) {
      return;
    }
    // 连上时屏幕睡着、还不知道在看哪块：推的是主显示器。正在看的被拔了：推流进程改推清单里的第一块，不一定是主显示器
    // （sunshine 的 refresh_displays）
    if (const int now = m_display == 0 ? primaryDisplay() : displays.first().toMap().value("index").toInt(); now != 0) {
      m_display = now;
      emit changed();
    }
  }

  void SessionModel::onUpdate(const pb::ConnectUpdate &u) {
    if (!u.requestId().isEmpty()) {
      m_requestId = u.requestId();
    }
    if (u.hasWaitingSecondsLeft()) {
      m_phase = Waiting;
      m_secondsLeft = static_cast<int>(u.waitingSecondsLeft());
      m_queuePosition = static_cast<int>(u.queuePosition());
      emit changed();
    } else if (u.hasGrant()) {
      onGrant(u.grant());
    } else if (u.hasClipboard()) {
      if (m_phase == Streaming) {
        if (!u.clipboard().image().isEmpty()) {
          m_clip.writeImage(u.clipboard().image());
        } else {
          m_clip.write(u.clipboard().text());
        }
        if (u.clipboard().truncated()) {
          emit notice(codeText("TOO_LARGE"));  // 对方复制的超过 1 MB，这边只拿到前 1 MB
        }
      }
    } else if (u.hasFileChunk()) {
      if (m_phase == Streaming) {  // 组网服务只在会话中交来；串流窗口已经关了（正在收尾）就不收
        m_files.accept(u.fileChunk());
      }
    } else if (u.hasDisplays()) {
      followDisplays(displayMaps(u.displays().displays()));  // 只换数据：尺寸变了画面自己跟着变，不用重开流
    } else if (u.hasReconnecting()) {
      if (m_phase != Streaming) {
        return;
      }
      beginReconnect();
      m_peerReachable = u.reconnecting().peerReachable();
      if (m_peerReachable && !m_streamUp && !m_session) {
        relaunchStream();  // 到对方的连接通了：马上重开流，不等定时重试
      }
    } else if (u.hasResumed()) {
      if (m_reconnecting) {
        const int seconds = m_secondsDown;
        stopReconnect();
        emit notice(tr("已恢复画面（重连用了 %1 秒）").arg(seconds));
      }
    } else if (u.hasRefused()) {
      fail(codeText(u.refused().code(), u.refused().detail()));
    } else if (u.hasEnded() && m_phase != Idle && m_phase != Failed) {
      // Idle：是我们自己关窗口断开的；Failed：握手失败后我们发的断开引来的回音，保留第一条原因
      // 会话结束：推流进程已被踢（Ended 在 Kicked 之后才发，design.md 第 4 步 F1），串流窗口自己会关
      m_dropped = m_reconnecting;  // 重连期间结束的（含 60 秒没连上）：盖住窗口说明，不只是设备页上一句话
      m_endedAfterStream = m_phase == Streaming;
      endStreaming();
      fail(codeText(u.ended().code(), u.ended().detail()));
    }
  }

  void SessionModel::onGrant(const pb::Grant &g) {
    if (!g.hostName().isEmpty()) {
      m_deviceName = g.hostName();  // 用连接码连的：被控端放行时报上自己的名字（R-036）
    }
    if (!g.displays().isEmpty()) {
      // 对方当场给的比设备列表里的新，连接码直连时也只有它（R-044）；要在按屏幕定画质之前换上
      setDisplays(displayMaps(g.displays()));
      m_display = primaryDisplay();
    }
    m_savedQuality = quality();  // 默认值；下面跟随屏幕、会话中调画质改的都只是这次，endStreaming 改回去
    if (matchDisplay()) {
      applyNativeQuality();
    }
    if (fakeStream()) {
      // 开发用：假组网里没有推流进程，不握手、不开 moonlight，直接进“串流中”让替身窗口和工具条出来
      m_phase = Streaming;
      m_streamUp = true;
      m_clip.setRequestId(m_requestId);
      m_clip.pushCurrent();
      m_transfer.setRequestId(m_requestId);
      emit changed();
      return;
    }
    m_phase = Preparing;
    m_hostStarting = false;
    const auto stop = std::make_shared<std::atomic_bool>(false);
    m_stopPreparing = stop;
    emit changed();
    QPointer<SessionModel> self(this);
    QThreadPool::globalInstance()->start([self, g, stop] {
      Prepared p = prepare(g, *stop, [self, stop] {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, stop] {
          if (self && !*stop) {
            self->m_hostStarting = true;
            emit self->changed();
          }
        });
      });
      QMetaObject::invokeMethod(QCoreApplication::instance(), [self, p, stop] {
        if (!self || *stop) {  // 看 stop 不看步骤：取消后马上又连一次，步骤又是 Preparing，但这份结果是上一次的
          delete p.computer;  // 期间取消了或会话已结束
          return;
        }
        if (!p.computer) {
          self->cancel();  // 已经放行：告诉对方结束会话，别让对方的提示条挂到放行码过期
          self->fail(p.error);
          return;
        }
        self->m_computer = p.computer;
        self->m_app = p.app;
        self->m_phase = Streaming;
        self->m_clip.setRequestId(self->m_requestId);
        self->m_clip.pushCurrent();  // 连接前复制的文字也带过去
        self->m_transfer.setRequestId(self->m_requestId);
        self->startSession();
      });
    });
  }

  void SessionModel::startSession() {
    // 远程桌面用绝对鼠标（moonlight 设置里的“为远程桌面优化鼠标”）：moonlight 默认是游戏用的相对鼠标，把本机光标藏起来
    // 锁在串流窗口里，移不到顶上的串流工具条，画质、显示器、断开都点不到（2026-12-11 用户反馈）；绝对鼠标下光标
    // 和对面的位置一一对应，也不会出现两边速度不一致。输入处理在 Session 里按偏好建，所以在这之前设；之后存画质时会一并存进设置文件，这本来就是本产品要的默认值。
    StreamingPreferences::get()->absoluteMouseMode = true;
    // 远程默认开成普通窗口，不全屏（2026-12-14 用户：“远程时默认窗口模式，不要默认全屏”）：开着窗口还能看到、点到本机，
    // 要全屏点工具条的“全屏”。moonlight 自己的默认是全屏；窗口模式下它切全屏用的仍是“全屏桌面”（session.cpp 按 windowMode 选）。
    // 例外：别的标签正全屏着，新连的这台也全屏（setBackground 告诉串流库，specs/006 R-602）。
    StreamingPreferences::get()->windowMode = StreamingPreferences::WM_WINDOWED;
    m_windowed = true;
    // 被控端是 Mac：它截屏不带光标（Sunshine 补丁 0006 mac-no-cursor），这边一直显示本机光标。画进画面的光标要等
    // 截屏、编码、网络、解码一整圈，Mac 的截屏又慢，2026-12-12 用户 Win 控制 Mac：“在 Mac 上看很流畅，看控制界面鼠标有延迟”。
    // 被控端是 Windows（0.1.41 起）也一样：开流时请它别画指针，这边显示本机的。2026-12-13 用户 Win 控制 Win 拖动时指针
    // 跟着画面一顿一顿，选“改成本机指针”。
    // 代价：光标形状一直是本机的箭头，不跟着对方变成文字光标、调整大小的箭头。旧版 Windows 被控端照旧只显示画面里的光标（0012）。
    StreamingPreferences::get()->meridiandeskLocalCursor = m_hostDrawsNoCursor;
    // 一边是 Mac、一边是 PC 时对调 Ctrl 和 Win/Command（moonlight 补丁 swap-ctrl-cmd）：PC 上按 Ctrl+C 到 Mac 是 Command+C，
    // Mac 上按 Command+C 到 PC 是 Ctrl+C，复制、粘贴、全选、撤销都按各自习惯的键。2026-12-12 用户 Win 控制 Mac：“无法使用复制粘贴快捷键”。
    // 代价：PC 上要按 Mac 的 Control（如 Control+点按出右键菜单）得按 Win 键，且鼠标要在远程画面上（R-043 才接管 Win 键）。
#ifdef Q_OS_MACOS
    constexpr bool clientIsMac = true;
#else
    constexpr bool clientIsMac = false;
#endif
    StreamingPreferences::get()->meridiandeskSwapCtrlMeta = m_hostIsMac != clientIsMac;
    // 控制 Mac 时 Caps Lock 切换 Mac 的输入法（moonlight 补丁 caps-switch-input，发 Control+空格“选择上一个输入法”）：
    // 2026-12-12 用户：“只有控制 mac 时用 Caps Lock 切换语言”。代价：控制 Mac 时按不出大写锁定，要大写按住 Shift。
    StreamingPreferences::get()->meridiandeskCapsSwitchesInput = m_hostIsMac;
    // R-043 系统快捷键跟着鼠标走（moonlight 补丁 syskeys）：鼠标在远程画面上，窗口、全屏都一样，Alt+Tab、Win+Tab、
    // Win 键、Mac 的 Command+Tab 发给被控电脑；鼠标在工具条上（setToolbarHovered）、移出画面、切到本机别的程序时留给本机。
    // 2026-12-14 用户定的，推翻先推荐的“全屏时交给远程、窗口留给本机”。一边 Win 一边 Mac 时补丁里还会换成对方的切换键。
    StreamingPreferences::get()->meridiandeskSysKeysFollowPointer = true;
#ifdef Q_OS_MACOS
    // Mac 上关垂直同步：连旧版 Windows 被控端时画面里看到的光标是对方画进视频的（0012 cursor-in-video，本机光标在画面里藏起来），
    // 开着垂直同步时 Metal 每帧都等屏幕刷新、窗口模式再过一遍系统合成，光标明显跟不上手
    // （2026-12-12 用户在 Mac 上控制 Windows：“鼠标有延迟，反而被控的电脑没有延迟”）。远程桌面跟手比偶尔撕裂要紧。
    // Windows 上没人反馈，照 moonlight 默认开着。
    StreamingPreferences::get()->enableVsync = false;
#endif
    // R-045 按显示器刷新一帧一帧放（moonlight 补丁 frame-pacing）：隔着公网和 Wi-Fi，帧到得早晚不一，到一帧画一帧时
    // 每秒重复 5～10 次，画面一顿一顿；排队放降到 1～2 次。代价：平稳线路多等 3～8 毫秒，抖的线路多等 10～22 毫秒
    StreamingPreferences::get()->framePacing = true;
    auto *session = new Session(m_computer, m_app);
    m_rate.follow(session, m_computer->uuid, StreamingPreferences::get()->bitrateKbps, StreamingPreferences::get()->fps);
    auto started = std::make_shared<bool>(false);
    connect(session, &Session::connectionStarted, this, [this, session, started] {
      *started = true;
      if (m_session == session) {
        m_streamUp = true;
        if (m_reconnecting) {
          reportStream(true);  // 重开流成了；“正在重连”什么时候结束由组网服务说（还要到对方的连接通）
        }
      }
    });
    // 出过画面以后 moonlight 再报错就是意外断流（session.cpp clConnectionTerminated；用户关窗口不报错）。
    // 这个处理先于 StreamSegue 自己的（连接先建）：先进“正在重连”，主窗口据此不弹 moonlight 的错误框（MainWindow.qml）
    connect(session, &Session::displayLaunchError, this, [this, session, started] {
      if (m_session == session && *started && m_phase == Streaming && !m_relaunching) {
        beginReconnect();
      }
    });
    connect(session, &Session::sessionFinished, this, [this, session] {
      if (m_session != session || m_phase != Streaming) {
        return;
      }
      m_session = nullptr;
      const bool wasUp = m_streamUp;
      m_streamUp = false;
      if (m_relaunching) {
        // 调画质：是我们自己让它结束的，按新画质再开一次（不带放行码，组网服务按会话绑定放行，design.md 第 5 条）。
        // 等 moonlight 的 StreamSegue 处理完同一个 sessionFinished（它会把自己弹出页面栈）再推新的，免得新页面被它弹掉
        m_relaunching = false;
        QTimer::singleShot(0, this, [this] {
          if (m_phase == Streaming) {
            startSession();
          }
        });
        return;
      }
      if (m_reconnecting) {
        // 断流：告诉组网服务没画面了，等它说到对方通了再开。重开流没成：到对方已经通了的话过一会儿再试
        if (wasUp) {
          reportStream(false);
        } else if (m_peerReachable) {
          m_retry->start();
        }
        return;
      }
      // 用户关了串流窗口（或第一次开流就失败）：就是要断开，告诉组网服务结束会话（否则它按掉线处理，留 60 秒重连宽限）
      cancel();
      endStreaming();
      m_phase = Idle;
      emit changed();
    });
    m_session = session;
    m_last = session;
    emit changed();
    emit streamReady(m_app.name);
  }

  void SessionModel::beginReconnect() {
    if (m_reconnecting) {
      return;
    }
    m_reconnecting = true;
    m_secondsDown = 0;
    m_peerReachable = false;
    m_downTick->start();
    emit changed();
  }

  void SessionModel::stopReconnect() {
    m_downTick->stop();
    m_retry->stop();
    m_peerReachable = false;
    if (m_reconnecting) {
      m_reconnecting = false;
      emit changed();
    }
  }

  void SessionModel::relaunchStream() {
    if (fakeStream()) {
      m_streamUp = true;  // 替身画面没有 moonlight：当作重开成了
      reportStream(true);
      return;
    }
    if (!m_computer) {
      return;
    }
    m_computer->meridiandeskGrant.clear();  // 放行码早用掉了；重开流靠会话绑定（证书指纹，组网地址）
    startSession();
  }

  void SessionModel::reportStream(bool playing) {
    pb::StreamReport r;
    r.setRequestId(m_requestId);
    r.setPlaying(playing);
    whenDone(ipc().ReportStream(r), this, [](QGrpcCallReply *, const QGrpcStatus &) {});
  }

  void SessionModel::toggleWindowed() {
    if (!windowAction(Session::MeridianDeskToggleFullscreen)) {
      return;
    }
    if (m_minimized) {
      m_minimized = false;  // 这一下只是从任务栏回到画面（串流那边同样只还原、不切换）
      return;
    }
    m_windowed = !m_windowed;
    emit changed();
  }

  void SessionModel::streamSeen(bool fullscreen) {
    m_minimized = false;
    if (m_windowed == fullscreen) {
      m_windowed = !fullscreen;
      emit changed();
    }
  }

  void SessionModel::setToolbarHovered(bool hovered) {
    if (!m_session.isNull()) {
      m_session->setToolbarHovered(hovered);
    }
  }

  bool SessionModel::setBackground(bool background, bool fullscreen) {
    m_clip.setPaused(background);
    m_rate.setBackground(background);
    if (fakeStream() && !background && m_windowed == fullscreen) {
      m_windowed = !fullscreen;
      emit changed();
    }
    return Session::setMeridianDeskBackground(background, fullscreen);
  }

  void SessionModel::minimizeStream() {
    if (windowAction(Session::MeridianDeskMinimize)) {
      m_minimized = true;
    }
  }

  QRect SessionModel::streamWindowRect() const {
#ifdef Q_OS_WIN
    // 本进程里看得见、没最小化的 SDL 窗口就是串流窗口（moonlight 一次只开一个）
    struct Find {
      HWND hwnd = nullptr;
    } find;
    EnumWindows(
      [](HWND h, LPARAM p) -> BOOL {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        wchar_t cls[32] = {};
        GetClassNameW(h, cls, 32);
        if (pid == GetCurrentProcessId() && IsWindowVisible(h) && !IsIconic(h) && wcscmp(cls, L"SDL_app") == 0) {
          reinterpret_cast<Find *>(p)->hwnd = h;
          return FALSE;
        }
        return TRUE;
      },
      reinterpret_cast<LPARAM>(&find));
    RECT r;
    if (!find.hwnd || !GetWindowRect(find.hwnd, &r)) {
      return {};
    }
    // Win 上 Qt 的屏幕左上角就是物理坐标，屏内按缩放比折成逻辑坐标
    const QPoint phys((r.left + r.right) / 2, (r.top + r.bottom) / 2);
    for (QScreen *s : QGuiApplication::screens()) {
      const QRect g = s->geometry();
      const qreal dpr = s->devicePixelRatio();
      if (QRect(g.topLeft(), g.size() * dpr).contains(phys)) {
        return QRect(g.x() + qRound((r.left - g.x()) / dpr), g.y() + qRound((r.top - g.y()) / dpr),
                     qRound((r.right - r.left) / dpr), qRound((r.bottom - r.top) / dpr));
      }
    }
#endif
    return {};
  }

  bool SessionModel::windowAction(int action) {
    if (m_phase != Streaming) {
      return false;
    }
    if (!m_session.isNull()) {
      m_session->requestWindowAction(action);
    } else if (!fakeStream()) {
      return false;
    }
    emit windowActionRequested(action);  // 替身画面（fakeStream）照着做，假组网上也能验这两个按钮
    return true;
  }

  void SessionModel::switchDisplay(int index) {
    if (m_phase != Streaming || index == m_display) {
      return;
    }
    pb::SwitchDisplayRequest req;
    req.setRequestId(m_requestId);
    req.setDisplayIndex(static_cast<quint32>(index));
    whenDone(ipc().SwitchDisplay(req), this, [this, index](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = reply->read<pb::Result>();
      if (!status.isOk() || !r) {
        emit notice(codeText("UNAVAILABLE"));
        return;
      }
      if (!r->code().isEmpty()) {
        emit notice(codeText(r->code(), r->detail()));
        return;
      }
      m_display = index;
      emit changed();
      for (const QVariant &d : m_displays) {
        if (d.toMap().value("index").toInt() == index) {
          emit notice(tr("已切到%1").arg(d.toMap().value("name").toString()));
        }
      }
    });
  }

  void SessionModel::setDisplayScale(int index, const QVariantMap &step) {
    if (m_phase != Streaming || m_scaleBusy || step.value("isCurrent").toBool()) {
      return;
    }
    pb::DisplayScale scale;
    scale.setPercent(step.value("percent").toUInt());
    scale.setLooksLikeWidth(step.value("looksLikeWidth").toUInt());
    scale.setLooksLikeHeight(step.value("looksLikeHeight").toUInt());
    pb::SetDisplayScaleRequest req;
    req.setRequestId(m_requestId);
    req.setDisplayIndex(static_cast<quint32>(index));
    req.setScale(scale);
    m_scaleBusy = true;
    emit changed();
    const QString text = step.value("text").toString();
    whenDone(ipc().SetDisplayScale(req), this, [this, id = m_requestId, text](QGrpcCallReply *reply, const QGrpcStatus &status) {
      if (id != m_requestId) {
        return;  // 等的时候会话结束、又连了一次（对方最多要十几秒）：这个答复和现在这次无关
      }
      m_scaleBusy = false;
      emit changed();
      auto r = status.isOk() ? reply->read<pb::Result>() : std::nullopt;
      emit notice(!r ? codeText("UNAVAILABLE") : r->code().isEmpty() ? tr("缩放已改成%1").arg(text) : codeText(r->code(), r->detail()));
    });
  }

  void SessionModel::changeQuality(int width, int height, int fps, int bitrateKbps) {
    if (m_phase != Streaming) {
      return;
    }
    // 只改内存里的偏好、不 save()：只影响这次连接，会话结束时 endStreaming 改回去（默认值在本机设置里改）
    applyQuality({{"width", width}, {"height", height}, {"fps", fps}, {"bitrateKbps", bitrateKbps}});
    emit changed();
    if (m_session) {
      m_relaunching = true;
      m_computer->meridiandeskGrant.clear();  // 放行码只能用一次；重开流靠会话绑定（证书指纹，组网地址）
      m_session->interrupt();
    }
  }

  void SessionModel::disconnect() {
    if (m_phase != Streaming) {
      return;
    }
    stopReconnect();  // 正在重连时点“不等了，断开”：下面重开流的那个结束时按断开处理
    if (m_session) {
      m_session->interrupt();  // 串流窗口关掉后 sessionFinished 里告诉组网服务、收尾
      return;
    }
    cancel();  // 替身画面：没有 moonlight 会话，直接结束
    endStreaming();
    m_phase = Idle;
    emit changed();
  }

  void SessionModel::endStreaming() {
    m_windowed = true;  // 下次开流也从窗口开始（startSession 再设一次）
    m_minimized = false;
    m_clip.setRequestId({});
    m_files.abortAll();  // 没收完的不留半截（R-031）
    m_transfer.setRequestId({});  // 传到一半的停掉；被控端的半截由它自己删（R-047）
    m_relaunching = false;
    m_streamUp = false;
    stopReconnect();
    if (!m_savedQuality.isEmpty() && m_savedQuality != quality()) {
      applyQuality(m_savedQuality);
    }
    if (m_saveDefaults) {
      StreamingPreferences::get()->save();
      m_saveDefaults = false;
    }
    m_savedQuality.clear();
    if (m_computer) {
      // Session 只借用 NvComputer；最后一个 Session 由 QML 垃圾回收删掉时它已不再用，跟着它一起释放
      NvComputer *computer = m_computer;
      m_computer = nullptr;
      if (m_last) {
        connect(m_last, &QObject::destroyed, [computer] { delete computer; });
      } else {
        delete computer;
      }
    }
  }

  Session *SessionModel::takeSession() {
    return m_session;  // 不清空：断开、调画质、断流都要认它（K-04 清空过，结果关窗口和调画质的处理都没生效）
  }

  void SessionModel::cancel() {
    if (m_phase == Asking || m_phase == Waiting) {
      withdraw();
      return;
    }
    if (m_requestId.isEmpty()) {
      return;
    }
    pb::RequestRef ref;
    ref.setRequestId(m_requestId);
    ++m_farewells;
    whenDone(ipc().Disconnect(ref), this, [this](QGrpcCallReply *, const QGrpcStatus &) { saidFarewell(); });  // 已放行：结束会话
    if (m_phase == Preparing) {
      m_phase = Idle;  // 自己不等了，不用再报“对方结束了会话”；握手失败时调用方紧接着 fail
      emit changed();
    }
  }

  void SessionModel::withdraw() {
    // 界面马上回到没有连接：对方卡住、连不上时等不到回音（用户 2026-12-29）。流不能一扔了之：光断流对方不撤请求
    // （peer.go RequestControl），允许弹窗会一直挂着，放行了还会占着会话。留它在后台，一知道请求编号就撤回，等组网服务自己关
    auto *stream = m_stream.release();
    stream->setParent(this);
    QObject::disconnect(stream, nullptr, this, nullptr);
    const auto revoke = [this](const QString &id, bool granted) {
      pb::RequestRef ref;
      ref.setRequestId(id);
      ++m_farewells;
      whenDone(granted ? ipc().Disconnect(ref) : ipc().Cancel(ref), this, [this](QGrpcCallReply *, const QGrpcStatus &) { saidFarewell(); });
    };
    ++m_farewells;  // 这条流本身也算：它没关之前，对方还可能放行
    auto revoked = std::make_shared<bool>(!m_requestId.isEmpty());
    if (*revoked) {
      revoke(m_requestId, false);
    }
    connect(stream, &QGrpcServerStream::messageReceived, this, [stream, revoke, revoked] {
      const auto u = stream->read<pb::ConnectUpdate>();
      if (!u || u->requestId().isEmpty()) {
        return;
      }
      if (u->hasGrant()) {
        revoke(u->requestId(), true);  // 撤回和对方点允许撞上了
      } else if (u->hasWaitingSecondsLeft() && !*revoked) {
        revoke(u->requestId(), false);
      }
      *revoked = true;
    });
    connect(stream, &QGrpcServerStream::finished, this, [this, stream] {
      stream->deleteLater();
      saidFarewell();
    });
    m_requestId.clear();
    m_phase = Idle;
    emit changed();
  }

  void SessionModel::saidFarewell() {
    if (--m_farewells == 0) {
      emit farewellsDone();
    }
  }

  void SessionModel::dismiss() {
    if (m_phase == Failed) {
      m_phase = Idle;
      m_message.clear();
      m_dropped = false;
      emit changed();
    }
  }

  void SessionModel::fail(const QString &message) {
    m_phase = Failed;
    m_message = message;
    emit changed();
  }

}  // namespace meridiandesk::app
