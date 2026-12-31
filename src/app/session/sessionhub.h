// 主程序这一头的标签管理（specs/006 多设备标签页，R-601～R-608）：每台被控电脑起一个画面进程（sessionlink.h），
// 这里管有哪些标签、谁在前面、正在等的那一次连接，以及设备列表窗口什么时候藏、什么时候回来。
// 为什么一台一个进程：串流库的连接状态整个进程一份（design.md「总体」）。画面进程不是子进程（startDetached）：
// QProcess 析构会当场杀掉它，来不及告诉对方会话结束；套接字断了它自己会收尾退出（R-608）。
#pragma once

#include <memory>
#include <QJsonObject>
#include <QLocalServer>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QVariantMap>
#include <vector>

#include "sessionmodel.h"

class QLocalSocket;

namespace meridiandesk::app {

  /// 给设备页用的单例。phase 这一组属性说的是“正在等的那一次连接”，出了画面就归到标签里、回到 Idle
  class SessionHub: public QObject {
    Q_OBJECT
    /// 正在等的那次连接到哪一步（SessionModel.Phase）；没有是 Idle，没连上或最后一台结束了是 Failed
    Q_PROPERTY(int phase READ phase NOTIFY changed)
    /// 那次连的是设备列表里的哪台；没在等、用连接码连的为空
    Q_PROPERTY(QString pendingId READ pendingId NOTIFY changed)
    /// 那台的名字
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY changed)
    /// 没连上、结束的原因
    Q_PROPERTY(QString message READ message NOTIFY changed)
    /// 等对方允许：剩余秒数
    Q_PROPERTY(int secondsLeft READ secondsLeft NOTIFY changed)
    /// 等对方允许：前面还有几个请求
    Q_PROPERTY(int queuePosition READ queuePosition NOTIFY changed)
    /// 对方的推流服务还没起来，正在等它
    Q_PROPERTY(bool hostStarting READ hostStarting NOTIFY changed)
    /// message 说的是看过画面以后会话结束了，不是没连上
    Q_PROPERTY(bool endedAfterStream READ endedAfterStream NOTIFY changed)
    /// 正在控制几台
    Q_PROPERTY(int count READ count NOTIFY changed)
    /// 正在控制的是设备列表里的哪几台
    Q_PROPERTY(QStringList controllingIds READ controllingIds NOTIFY changed)
    /// 设备列表窗口被用户关了：最后一台断开时跟着退出，不再弹出来
    Q_PROPERTY(bool quitWhenDone READ quitWhenDone WRITE setQuitWhenDone NOTIFY changed)
    /// 设备列表窗口；第一台的等待画面出在它的位置上
    Q_PROPERTY(QWindow *mainWindow READ mainWindow WRITE setMainWindow NOTIFY changed)

  public:
    /// 建好时没有连接；第一次点连接才开始听套接字
    explicit SessionHub(QObject *parent = nullptr);
    ~SessionHub() override;

    /// 连接一台（device 是 DevicesModel.device(id)）。已经在控制它就切过去；另一台还在等时忽略；满 6 台时说明原因
    Q_INVOKABLE void connectTo(const QString &deviceId, const QString &deviceName, const QVariantMap &device);
    /// 用连接码连（R-036）
    Q_INVOKABLE void connectDirect(const QString &code, const QString &pin);
    /// 取消正在等的那次
    Q_INVOKABLE void cancel();
    /// 看完失败、结束的原因
    Q_INVOKABLE void dismiss();
    /// 「切到画面」：把正在控制的这台换到前面
    Q_INVOKABLE void showDevice(const QString &deviceId);
    /// 设备列表里点「断开连接」
    Q_INVOKABLE void disconnectDevice(const QString &deviceId);
    /// 设备列表更新了：正在控制的那几台的连接方式、延迟告诉画面进程（SessionModel::followLink）
    Q_INVOKABLE void followLink(const QVariantMap &device);
    /// 把现在这台的画面拿到前面来（Mac 上点程序坞图标时）
    Q_INVOKABLE void showCurrent();

    /// 见 phase 属性
    int phase() const { return m_phase; }
    QString pendingId() const { return m_pendingId; }
    QString deviceName() const { return m_deviceName; }
    QString message() const { return m_message; }
    int secondsLeft() const { return m_secondsLeft; }
    int queuePosition() const { return m_queuePosition; }
    bool hostStarting() const { return m_hostStarting; }
    bool endedAfterStream() const { return m_endedAfterStream; }
    /// 见 count 属性
    int count() const;
    /// 见 controllingIds 属性
    QStringList controllingIds() const;
    bool quitWhenDone() const { return m_quitWhenDone; }
    /// 见 quitWhenDone 属性
    void setQuitWhenDone(bool on);
    QWindow *mainWindow() const { return m_mainWindow; }
    /// 见 mainWindow 属性
    void setMainWindow(QWindow *window);

  signals:
    /// 任一属性变了
    void changed();
    /// 有画面出来了：设备列表窗口藏起来
    void hideMain();
    /// 点了加号，或最后一台断开了：设备列表窗口到前面来
    void showMain();

  private:
    /// 一台电脑
    struct Tab {
      QString id;
      qint64 pid = 0;
      QPointer<QLocalSocket> socket;
      QJsonObject request;  // 要连谁；画面进程连上套接字后交给它
      QJsonObject state;  // 它最近一次报的
      QString deviceId;
      bool listed = false;  // 出过画面，标签条上有它
      bool closing = false;  // 用户关了，等别的画面露出来再断
      bool ask = false;  // 要关它但还有文件没传完：露出来以后问一句
    };

    Tab *find(const QString &id) const;
    Tab *findDevice(const QString &deviceId) const;
    /// 起一个画面进程去做 request
    void open(const QJsonObject &request, const QString &deviceId, const QString &name);
    /// 开始听；失败返回 false
    bool listen();
    /// 画面进程连上来了，报了自己是哪个标签
    void adopt(QLocalSocket *socket);
    /// 画面进程说的话
    void onTab(const QString &id, const QString &type, const QJsonObject &body);
    /// 画面进程报了会话的情况
    void onState(Tab *tab, const QJsonObject &state);
    /// 换到这台；已经在前面就再拿到前面一次
    void activate(Tab *tab);
    /// 新的那台露出来了（或等够了）：别的都藏起来，等着关的关掉
    void settle();
    /// 等着关的都断开
    void dropClosing();
    /// 关一台；还有文件没传完、又没确认过（sure）时先切过去问
    void close(Tab *tab, bool sure);
    /// 这台没了：去掉标签，换到相邻的，没有别的就回设备列表。reason 不空时告诉用户
    void finish(const QString &id, const QString &reason);
    /// 正在等的那次没连上
    void refuse(const QString &name, const QString &reason, bool ended);
    /// 标签条要的那份
    QVariantList tabs() const;
    /// 标签条变了就发给每个画面进程
    void broadcast();

    std::vector<std::unique_ptr<Tab>> m_tabs;  // 按连上的先后
    QLocalServer m_server;
    QTimer m_late;  // 新的那台迟迟没说露出来：到点照样往下走
    QString m_front;  // 在前面的是哪个标签
    QString m_pending;  // 正在等的是哪个标签
    QJsonObject m_frame;  // 画面窗口现在的位置（windowframe.h）；还没有过画面时为空
    bool m_fullscreen = false;
    bool m_settled = true;  // m_front 已经露出来了
    bool m_hideMain = false;  // 露出来以后把设备列表藏起来
    QVariantList m_sent;  // 上次发的标签条
    int m_phase = SessionModel::Idle;
    QString m_pendingId, m_deviceName, m_message;
    int m_secondsLeft = 0, m_queuePosition = 0;
    bool m_hostStarting = false, m_endedAfterStream = false, m_quitWhenDone = false;
    QPointer<QWindow> m_mainWindow;
  };

}  // namespace meridiandesk::app
