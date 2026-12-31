// 控制端一次连接的视图模型（design.md 3b「视图模型」SessionModel；R-005 不输 PIN 出画面、R-006 请求控制）。
// 点连接 → ipc.Connect（流在整个会话期间开着）→ 等对方允许 → 拿到放行（Grant）→ 用放行里的地址和钉住的推流服务端证书
// 建一台 moonlight 的 NvComputer，带上放行码开流（补丁 client-skip-pin）→ 交给 moonlight 的 StreamSegue 出画面。
// 会话中（K-04，R-007、D-13）：串流工具条调画质（moonlight 断开再按新画质开流，靠会话绑定放行）、切显示器（ipc.SwitchDisplay，
// 不重开流）、改对方的显示缩放（ipc.SetDisplayScale，R-044）、断开；两端剪贴板文本同步（ClipboardSync）。
// 画质默认值就是 moonlight 的 StreamingPreferences（1920×1080、60 帧、码率按 moonlight 的默认算法），工具条里改的只影响这次连接，会话结束后恢复。
// 断网重连（K-09，R-018）：moonlight 意外断流时不关会话，回报组网服务（ipc.ReportStream）、显示“正在重连”，
// 组网服务说到对方的连接通了就不带放行码重开流；“正在重连”什么时候结束、60 秒放弃都由组网服务定（reconnect.go）。
#pragma once

#include <atomic>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariant>

#include "../ipc/ipcclient.h"
#include "clipboardsync.h"
#include "filereceiver.h"
#include "../files/filetransfer.h"
#include "ratelink.h"
#include "streaming/session.h"

namespace meridiandesk::app {

  /// 给 QML 用的“当前这次连接”。一个进程只有一次连接（串流库的状态整个进程一份）；同时控制几台时一台一个画面进程
  /// （sessionhub.h）。主程序里也有一个，只管本机设置的画质默认值，不连接。
  class SessionModel: public QObject {
    Q_OBJECT
    /// 进行到哪一步
    Q_PROPERTY(Phase phase READ phase NOTIFY changed)
    /// 连的是哪台电脑（显示名）
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY changed)
    /// 它长什么样：desktop / laptop / mini / imac；用连接码连的不知道，为空
    Q_PROPERTY(QString formFactor READ formFactor NOTIFY changed)
    /// 等对方允许：剩余秒数
    Q_PROPERTY(int secondsLeft READ secondsLeft NOTIFY changed)
    /// 等对方允许：前面还有几个请求在排队
    Q_PROPERTY(int queuePosition READ queuePosition NOTIFY changed)
    /// 失败或结束时给用户看的一句话（errors.md 的界面文字）
    Q_PROPERTY(QString message READ message NOTIFY changed)
    /// 被控端的显示器，每项的内容见 devicesmodel.h 的 displayMaps。连接时先用设备列表里的，放行时换成对方当场给的，
    /// 会话中对方改了缩放、分辨率或插拔显示器再整份换（R-044）。单独一个信号：菜单里的按钮跟着它重建，别的属性变了不该惊动它
    Q_PROPERTY(QVariantList displays READ displays NOTIFY displaysChanged)
    /// 正在等对方改完显示缩放（R-044）：这时各档不能点
    Q_PROPERTY(bool scaleBusy READ scaleBusy NOTIFY changed)
    /// 已放行，但对方的推流服务还没起来（刚开机、刚更新），正在等它（hostinfo.h）
    Q_PROPERTY(bool hostStarting READ hostStarting NOTIFY changed)
    /// 正在推的显示器编号（Display.index）
    Q_PROPERTY(int currentDisplay READ currentDisplay NOTIFY changed)
    /// 这次连接的画质：{ width, height, fps, bitrateKbps }
    Q_PROPERTY(QVariantMap quality READ quality NOTIFY changed)
    /// 串流中被控端此刻用的码率，随线路自动调（R-045）；没在串流、对方不支持时是 0。单独一个信号：它几秒就变一次
    Q_PROPERTY(int liveBitrateKbps READ liveBitrateKbps NOTIFY liveBitrateChanged)
    /// 画质默认值（本机设置「画质默认值」，存在磁盘上）：{ width, height, fps, bitrateKbps }；会话中调过的不算
    Q_PROPERTY(QVariantMap defaultQuality READ defaultQuality NOTIFY changed)
    /// 码率没有手动定过、又跟随那台电脑的屏幕：开流时按屏幕大小算，设置页写“自动”
    Q_PROPERTY(bool autoBitrate READ autoBitrate NOTIFY changed)
    /// 分辨率跟随那台电脑的屏幕（默认开）：开流时用对方当前显示器的原生分辨率、码率按分辨率放大，
    /// 不再把 2K、4K 屏压成 1080p 再放大（2026-12-11 用户反馈“画质不清”）。存在本机设置里
    Q_PROPERTY(bool matchDisplay READ matchDisplay WRITE setMatchDisplay NOTIFY changed)
    /// 连接方式：direct / relay（连接时从设备列表拿）和延迟毫秒
    Q_PROPERTY(QString linkKind READ linkKind NOTIFY linkChanged)
    Q_PROPERTY(int latencyMs READ latencyMs NOTIFY linkChanged)
    /// 这次连的是设备列表里的哪台（Device.id）；没连过、用连接码连的是空的
    Q_PROPERTY(QString deviceId READ deviceId NOTIFY linkChanged)
    /// 正在重连（画面或到对方的连接断了，最多 60 秒）
    Q_PROPERTY(bool reconnecting READ reconnecting NOTIFY changed)
    /// 这次断开已经等了几秒（正在重连时每秒加一）
    Q_PROPERTY(int secondsDown READ secondsDown NOTIFY changed)
    /// 会话是重连没成功结束的：失败提示显示成盖住窗口的“会话已断开”，而不是设备页上的一句话
    Q_PROPERTY(bool dropped READ dropped NOTIFY changed)
    /// 失败提示说的是“看过画面以后会话结束了”（对方断开、被收回），不是没连上：设备页写“和某某的连接已结束”，
    /// moonlight 随后报的“会话已终止 错误代码 -1”不再弹（2026-12-12 用户在 Mac 上控制 Windows 时对方断开，两个提示都出来了）
    Q_PROPERTY(bool endedAfterStream READ endedAfterStream NOTIFY changed)
    /// 开发用替身画面：假组网里没有推流进程，放行后不开 moonlight，只打开替身窗口验工具条（MERIDIANDESK_FAKE_STREAM）
    Q_PROPERTY(bool fakeStream READ fakeStream CONSTANT)
    /// 串流窗口现在是窗口（不是全屏）：工具条按钮写“全屏”还是“窗口”
    Q_PROPERTY(bool windowed READ windowed NOTIFY changed)
    /// 点了“最小化”还没回来（读的时刻为准，不跟着任务栏点回来变；串流窗口的切换动画用）
    Q_PROPERTY(bool minimized READ minimized NOTIFY changed)
    /// 文件传输窗口（R-047）：两边的面板和传输列表；会话结束清空
    Q_PROPERTY(FileTransfer *transfer READ transfer CONSTANT)
    /// 这次是用连接码连的（公网直连，R-036）：不能传文件，控制中心里没有“文件传输”
    Q_PROPERTY(bool direct READ direct NOTIFY changed)

  public:
    /// 连接进行到的步骤
    enum Phase {
      Idle,  ///< 没有连接
      Asking,  ///< 已发请求，还没回音
      Waiting,  ///< 等对方点允许
      Preparing,  ///< 已放行，正在和推流进程握手
      Streaming,  ///< 串流窗口已打开
      Failed,  ///< 被拒、出错或会话已结束，message 说明原因
    };
    Q_ENUM(Phase)

    /// 建好时没有连接
    explicit SessionModel(QObject *parent = nullptr);

    /// 连接一台电脑（推主显示器）。device 是 DevicesModel.device(id)：拿它的显示器列表和连接方式给工具条。已有连接时忽略。
    Q_INVOKABLE void connectTo(const QString &deviceId, const QString &deviceName, const QVariantMap &device = {});
    /// 设备列表更新时调，device 是正在连的这台（DevicesModel.device(deviceId)）：标题栏、工具条上的连接方式和延迟跟着变。
    /// 以前只在点连接时取一次，那时走中继、后来直连了也一直写“中继”，要重连才变（bugfix.md 2026-12-29）
    Q_INVOKABLE void followLink(const QVariantMap &device);
    /// 设备页「用连接码连接」：对方分享管理页上的连接码和 PIN（R-036）。对方的名字等放行时才知道（Grant.host_name）。
    Q_INVOKABLE void connectDirect(const QString &code, const QString &pin);

    /// 串流工具条“显示器”菜单：让对方推另一块显示器（不重开流）。结果经 notice 告诉工具条
    Q_INVOKABLE void switchDisplay(int index);

    /// 显示器面板「显示缩放」：把对方第 index 块屏幕改成 step 这一档（displays 里 scaleSteps 的一项）。做没做成经 notice 说；
    /// 打勾的那一档不在这里改，等对方把新的清单推过来（ConnectUpdate.displays）：对方做完是读回系统真值才报的，这里猜会猜错
    Q_INVOKABLE void setDisplayScale(int index, const QVariantMap &step);

    /// 串流工具条“画质”面板：按新画质断开再开流，只影响这次连接
    Q_INVOKABLE void changeQuality(int width, int height, int fps, int bitrateKbps);

    /// 串流工具条“断开”：结束会话、关掉串流窗口
    Q_INVOKABLE void disconnect();

    /// 串流工具条“窗口 / 全屏”：串流窗口在全屏和普通窗口间切换，最小化着时先回到画面（用户 2026-12-11：
    /// 远程时要能回到本机处理事情，不用断开）。会话不断，画面和声音照常
    Q_INVOKABLE void toggleWindowed();

    /// 串流工具条“最小化”：串流窗口收到任务栏，露出本机桌面；工具条还在，点“全屏”或任务栏图标回来
    Q_INVOKABLE void minimizeStream();

    /// 鼠标在不在串流工具条上（R-043）：在上面时 Alt+Tab、Win 键这类系统快捷键留给本机，离开回到画面上又发给被控电脑
    Q_INVOKABLE void setToolbarHovered(bool hovered);
    /// 换到后台、回到前面（specs/006 R-604、R-605）：后台时串流窗口藏着、没声音、降码率、剪贴板不同步，会话和文件传输照常。
    /// fullscreen：回来时、或接着要开流时用全屏。返回 true 表示串流窗口开着，由它自己的事件循环照做
    bool setBackground(bool background, bool fullscreen);
    /// 串流窗口此刻在屏幕上的位置（Qt 的逻辑坐标）；找不到（最小化着、替身画面、Mac）时宽高为 0。
    /// 全屏、窗口、最小化切换时的过渡动画（WindowMorph）用：串流窗口是 SDL 的，不在 Qt 里。
    Q_INVOKABLE QRect streamWindowRect() const;

    /// 本机设置改画质默认值：存盘，下次连接起生效。会话中改的不动这次连接，会话结束时再存
    Q_INVOKABLE void setDefaultQuality(int width, int height, int fps, int bitrateKbps);
    /// 本机设置里点「恢复自动」：忘掉手动定的码率上限，存盘
    Q_INVOKABLE void resetBitrate();

    /// 连接到哪一步都能取消，界面马上回到没有连接；串流窗口已开时用 disconnect（它先停画面再收尾）。
    Q_INVOKABLE void cancel();

    /// 看完失败原因，回到没有连接
    Q_INVOKABLE void dismiss();

    /// 取走已准备好的 moonlight Session（交给 StreamSegue，所有权归 QML，和 moonlight 自己的 AppModel 一样）。
    /// 本模型还留着一个不拥有的指针：断开、调画质时要 interrupt 它，断流时要认出是不是它
    Q_INVOKABLE Session *takeSession();

    Phase phase() const { return m_phase; }
    QString deviceName() const { return m_deviceName; }
    QString formFactor() const { return m_formFactor; }
    /// 串流窗口（重新）出现在屏幕上，或进出了全屏：用户从任务栏点回来、按 moonlight 自己的快捷键切全屏，这里都不知道，以看到的为准
    Q_INVOKABLE void streamSeen(bool fullscreen);
    bool windowed() const { return m_windowed; }
    bool minimized() const { return m_minimized; }
    int secondsLeft() const { return m_secondsLeft; }
    int queuePosition() const { return m_queuePosition; }
    QString message() const { return m_message; }
    bool hostStarting() const { return m_hostStarting; }
    QVariantList displays() const { return m_displays; }
    int currentDisplay() const { return m_display; }
    bool scaleBusy() const { return m_scaleBusy; }
    /// 这次连接的画质：就是 moonlight 偏好里此刻的值
    QVariantMap quality() const;
    int liveBitrateKbps() const { return m_rate.kbps(); }
    QVariantMap defaultQuality() const { return m_savedQuality.isEmpty() ? quality() : m_savedQuality; }
    /// 码率是不是按那台电脑的屏幕自动定
    bool autoBitrate() const { return matchDisplay() && !bitrateChosen(); }
    /// 分辨率是否跟随那台电脑的屏幕（本机设置，默认开）
    bool matchDisplay() const;
    /// 改“跟随那台电脑的屏幕”，存盘，下次连接起生效
    void setMatchDisplay(bool on);
    QString deviceId() const { return m_deviceId; }
    QString linkKind() const { return m_linkKind; }
    int latencyMs() const { return m_latencyMs; }
    bool reconnecting() const { return m_reconnecting; }
    int secondsDown() const { return m_secondsDown; }
    bool dropped() const { return m_dropped; }
    /// 还有“断开”“撤回”没等到组网服务的回音：这时进程不能走（SessionLink::leave）
    bool farewellPending() const { return m_farewells > 0; }
    bool endedAfterStream() const { return m_endedAfterStream; }
    /// 见 transfer 属性
    FileTransfer *transfer() { return &m_transfer; }
    bool direct() const { return m_direct; }
    /// 开发用替身画面是否打开（见 fakeStream 属性）
    bool fakeStream() const;

  signals:
    /// 任一属性变了
    void changed();
    /// 发出去的“断开”“撤回”都有回音了
    void farewellsDone();
    /// 连接方式或延迟变了（followLink），或开始了新的一次连接
    void linkChanged();
    /// 被控端的显示器清单换了
    void displaysChanged();
    /// 自动码率换了一档，或者串流开始、结束（R-045）
    void liveBitrateChanged();
    /// 串流窗口要切全屏 / 窗口（0）或最小化（1）：真串流由 moonlight 做，这个信号给开发用替身画面照做
    /// 发出时 windowed、minimized 还是切换前的样子（WindowMorph 据此算从哪到哪）
    void windowActionRequested(int action);
    /// Session 已准备好：QML 调 takeSession() 后打开 StreamSegue；appName 是推流端的应用名（Desktop）
    void streamReady(const QString &appName);
    /// 工具条上要短暂显示的一句话（切到了哪块显示器、剪贴板只同步了前 1 MB、切换失败的原因）
    void notice(const QString &text);
    /// 被控端拖来的文件收完了（R-031）：串流画面右下角提示“收到 名字”，folderUrl 给“打开文件夹”
    void fileReceived(const QString &name, const QString &folderUrl);

  private:
    /// 串流中才把窗口动作交给 moonlight（或替身画面）；返回 false 表示现在没有串流窗口可动
    bool windowAction(int action);
    /// 还没放行就不等了：撤回请求，界面马上回到没有连接
    void withdraw();
    /// “断开”“撤回”有回音了
    void saidFarewell();
    /// 处理 Connect 流里的一条更新
    void onUpdate(const pb::ConnectUpdate &u);
    /// 换上一份显示器清单；和现在的一样就什么也不做（重连接回后对方会补发一次）
    void setDisplays(const QVariantList &displays);
    /// 换上会话中对方推来的清单，并跟住正在看的那块（R-044）
    void followDisplays(const QVariantList &displays);
    /// 主显示器的编号（R-007 默认推它）；清单是空的时为 0，对方按主显示器推
    int primaryDisplay() const;
    /// 拿到放行：后台握手，成功后发 streamReady
    void onGrant(const pb::Grant &g);
    /// 用 m_computer、m_app 建一个 moonlight Session 并交给 QML（第一次开流和调画质后重开流都走这里）
    void startSession();
    /// 会话彻底结束（不是调画质的断开）：停剪贴板同步、恢复画质默认值、放掉 NvComputer
    void endStreaming();
    /// moonlight 意外断流或组网服务说正在重连：进“正在重连”，开始计秒（已经在重连就什么也不做）
    void beginReconnect();
    /// 重开一次流（不带放行码，组网服务按会话绑定放行）；替身画面直接当作开成了
    void relaunchStream();
    /// 告诉组网服务串流窗口有没有画面（ipc.ReportStream）
    void reportStream(bool playing);
    /// 回到“没在重连”
    void stopReconnect();
    /// 进入失败状态并记下原因
    void fail(const QString &message);

    int m_farewells = 0;  // 发出去还没回音的“断开”“撤回”
    Phase m_phase = Idle;
    QString m_deviceId;
    QString m_deviceName;
    QString m_formFactor;
    QString m_requestId;
    int m_secondsLeft = 0;
    int m_queuePosition = 0;
    QString m_message;
    bool m_hostStarting = false;
    std::shared_ptr<std::atomic_bool> m_stopPreparing;  // 后台握手的停止开关；只在 Preparing 时有
    std::unique_ptr<QGrpcServerStream> m_stream;
    QPointer<Session> m_session;  // 正在跑的 moonlight Session（对象归 QML）；结束后置空
    QPointer<Session> m_last;  // 最近一个 Session，可能已结束、等 QML 回收：NvComputer 要等它销毁再释放
    NvComputer *m_computer = nullptr;  // 放行后握手得到的；一次会话里调画质重开流还用它，会话结束时释放
    NvApp m_app;
    bool m_relaunching = false;  // 调画质：这次 Session 结束后按新画质再开，不是断开
    bool m_windowed = true;  // 串流窗口现在是普通窗口；每次开流从窗口开始（2026-12-14 用户定），工具条“全屏”切换（toggleWindowed）
    bool m_minimized = false;  // 点了“最小化”还没回来（回来时由 streamSeen 清掉）
    bool m_streamUp = false;  // 串流窗口此刻有画面（moonlight connectionStarted 之后、sessionFinished 之前）
    bool m_reconnecting = false;
    int m_secondsDown = 0;
    bool m_dropped = false;
    bool m_endedAfterStream = false;
    bool m_hostIsMac = false;  // 这次连的是 Mac：它不把光标画进画面，开流时显示本机光标（startSession）
    bool m_hostDrawsNoCursor = false;  // 这次连的被控端能按请求不画指针：Mac，或 0.1.41 起的 Windows（startSession）
    bool m_peerReachable = false;  // 组网服务最近说到对方的连接通了：重开流失败后过一会儿再试
    QTimer *m_downTick = nullptr;  // 正在重连时每秒加一次 m_secondsDown
    QTimer *m_retry = nullptr;  // 重开流失败后隔一会儿再开
    QVariantList m_displays;
    int m_display = 0;
    bool m_scaleBusy = false;
    QString m_linkKind;
    bool m_direct = false;
    /// connectTo、connectDirect 共用：清掉上次的状态进“已发请求”，发 ipc.Connect 并跟着它的回音
    void start(const pb::ConnectRequest &req, const QString &deviceName, const QVariantMap &device, bool direct);
    int m_latencyMs = 0;
    /// 按对方当前显示器的原生分辨率设这次连接的画质（matchDisplay 开着时，放行后开流前调）
    void applyNativeQuality();
    /// 用户自己定过码率上限（没定过时存着的 20 兆比特每秒只是 1080p60 的默认值，不能拿去限制 4K）
    bool bitrateChosen() const;
    QVariantMap m_savedQuality;  // 开流前的画质默认值；调过画质的话会话结束时恢复
    bool m_saveDefaults = false;  // 会话中在本机设置改了默认值：会话结束恢复后存盘
    ClipboardSync m_clip;
    FileReceiver m_files;  // 会话中 0.1.51 及以前的被控端从发送浮窗拖来的文件，存进「下载」（R-031）；新版没有那个浮窗了
    RateLink m_rate;  // 按线路自动调码率（R-045）
    FileTransfer m_transfer;  // 文件传输窗口（R-047）
  };

  /// 本机推流客户端证书（moonlight 的 IdentityManager，每个系统用户一张）的 SHA-256 指纹，小写十六进制；
  /// 和推流进程 meridiandesk_host_x509.h 的算法一致（证书 DER 的 SHA-256）。
  QString clientCertSha256();

}  // namespace meridiandesk::app
