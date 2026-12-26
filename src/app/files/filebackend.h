// 文件传输窗口两边的“磁盘”（R-047）：本机的直接读写，远端的经组网服务让被控端去做。面板和传输队列只认 FileBackend，
// 发送和接收就是同一段代码换个方向。
// 两种都在自己的线程里干活、在建它的线程（主线程）里回结果：主线程同时跑着串流窗口的键盘鼠标，
// 几十兆每秒的收发和卡住的磁盘都不能压在上面。
#pragma once

#include <QObject>
#include <QThread>

#include <functional>

#include "ipc.qpb.h"

namespace meridiandesk::app {

  namespace pb = meridiandesk::ipc::v1;

  /// 能做文件操作的一边。
  class FileBackend: public QObject {
    Q_OBJECT

  public:
    /// 拿到结果时调；在建 FileBackend 的线程里
    using Done = std::function<void(const pb::FileReply &)>;
    using QObject::QObject;
    /// 做一次操作，call_id、request_id 不用填。自己先销毁的话 done 不调
    virtual void call(const pb::FileCall &c, Done done) = 0;
  };

  /// 本机磁盘（FileStore）。
  class LocalFiles: public FileBackend {
    Q_OBJECT

  public:
    /// 开工作线程
    explicit LocalFiles(QObject *parent = nullptr);
    /// 等手上那一次做完，删掉没写完的半截文件
    ~LocalFiles() override;
    void call(const pb::FileCall &c, Done done) override;
    /// 看这几个路径是文件还是文件夹、多大（不在了的不给）；在工作线程里看，断开的网络盘一问就是几十秒
    void look(const QStringList &paths, std::function<void(const QList<pb::FileEntry> &)> done);

  private:
    QThread m_thread;
    QObject *m_worker;  // 活在 m_thread 里，带着 FileStore；随线程结束释放
    class FileStore *m_store;  // 只在 m_thread 里碰
  };

  /// 被控端的磁盘（ipc.DoFile）。用自己的一条本机连接，不和主界面的订阅、剪贴板挤在一起。
  class RemoteFiles: public FileBackend {
    Q_OBJECT

  public:
    /// 开工作线程和自己的本机连接
    explicit RemoteFiles(QObject *parent = nullptr);
    ~RemoteFiles() override;
    /// 哪次会话；空 = 不在会话中，操作直接回 NOT_IN_SESSION
    void setRequestId(const QString &id) { m_requestId = id; }
    /// 现在是哪次会话
    QString requestId() const { return m_requestId; }
    void call(const pb::FileCall &c, Done done) override;

  private:
    QThread m_thread;
    QObject *m_worker;
    QString m_requestId;
  };

  /// 省几行：各种操作的 FileCall
  pb::FileCall listCall(const QString &path);
  /// 在 parent 里新建 name
  pb::FileCall makeDirCall(const QString &parent, const QString &name);
  /// 从 offset 起读 length 字节；length 为 0 只问大小和修改时间
  pb::FileCall readCall(const QString &path, qint64 offset, qint64 length);

}  // namespace meridiandesk::app
