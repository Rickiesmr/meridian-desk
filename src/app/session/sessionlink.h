// 画面进程这一头（specs/006 多设备标签页）：主程序（sessionhub.h）说连谁、露出来还是藏起来，这里驱动 SessionModel 和窗口照做，
// 再把会话的情况报回去。一个画面进程只管一台电脑，主程序不在了就断开会话、自己退出（R-608）。
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QWindow>

class QLocalSocket;

namespace meridiandesk::app {

  class SessionModel;

  /// 给画面进程的界面用的单例
  class SessionLink: public QObject {
    Q_OBJECT
    /// 标签条：每项 { id, name, kind（direct / relay / linking）, reconnecting, busy（还在传文件） }，按连上的先后
    Q_PROPERTY(QVariantList tabs READ tabs NOTIFY tabsChanged)
    /// 本进程是哪个标签
    Q_PROPERTY(QString selfId READ selfId CONSTANT)
    /// 这台在前面；不在时画面、小窗、等待页都不许露出来
    Q_PROPERTY(bool front READ front NOTIFY frontChanged)
    /// 该显示外层窗口（等待页、重连、断开说明）：串流窗口开着时不用。StreamSegue 经外层窗口的 meridiandeskStage 改它
    Q_PROPERTY(bool stage READ stage WRITE setStage NOTIFY frontChanged)
    /// 外层窗口（SessionWindow.qml）
    Q_PROPERTY(QWindow *stageWindow MEMBER m_stageWindow)
    /// 开发用替身画面的窗口；不用替身时为空
    Q_PROPERTY(QWindow *standIn MEMBER m_standIn)

  public:
    /// 本进程是主程序起来出画面的；registerTypes 之前就能问
    static bool isSessionProcess();

    /// 连上主程序；连不上就退出
    SessionLink(SessionModel *session, QObject *parent);

    /// 见 tabs 属性
    QVariantList tabs() const { return m_tabs; }
    QString selfId() const { return m_id; }
    bool front() const { return m_front; }
    bool stage() const { return m_stage; }
    /// 见 stage 属性
    void setStage(bool on);

    /// 点了某个标签
    Q_INVOKABLE void activate(const QString &id);
    /// 往后（1）、往前（-1）换一台
    Q_INVOKABLE void step(int by);
    /// 关一个标签。sure：已经问过“还有文件没传完”
    Q_INVOKABLE void close(const QString &id, bool sure = false);
    /// 断开全部
    Q_INVOKABLE void closeAll();
    /// 点了加号：打开设备列表
    Q_INVOKABLE void openDevices();
    /// 画面窗口动了（StreamWindow 看见的）：报给主程序，下一台好摆在同一个地方
    Q_INVOKABLE void windowMoved();

  signals:
    /// 标签条变了
    void tabsChanged();
    /// 换到前面、后面，或外层窗口该不该显示变了
    void frontChanged();
    /// 别的那台的消息，在画面上提示一句
    void notice(const QString &text);
    /// 要关这台，但还有文件没传完：问一句
    void askStop();

  private:
    /// 主程序说的话
    void onHub(const QString &type, const QJsonObject &body);
    /// 换到前面
    void show(const QJsonObject &body);
    /// 换到后面
    void hide();
    /// 报会话的情况；和上次一样就不发
    void report();
    /// 现在看得见的那个窗口（串流窗口、替身画面、外层窗口）
    void *visibleWindow() const;
    /// 带着窗口现在的位置发给主程序
    void tell(const char *type, QJsonObject body = {});
    /// 主程序不在了或叫退出：断开会话，对方收到后退出
    void leave();

    SessionModel *const m_session;
    QLocalSocket *m_socket;
    QString m_id;
    QVariantList m_tabs;
    qint64 m_hubPid = 0;
    bool m_front = false, m_stage = true, m_leaving = false;
    QJsonObject m_frame;  // 画面窗口该在的位置；空 = 还没有过，由 moonlight 按屏幕定
    QJsonObject m_sent;  // 上次报的
    void *m_streamWindow = nullptr;  // moonlight 的串流窗口；关掉以后可能是野的，只交给会先核对的函数
    QPointer<QWindow> m_stageWindow, m_standIn;
  };

}  // namespace meridiandesk::app
