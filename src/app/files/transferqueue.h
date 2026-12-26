// 文件传输窗口下半的“传输列表”（R-047）：排队、同时传几个、断了接着传、暂停、取消、重试。
// 一行是用户选的一个文件或文件夹；文件夹边列边传，里面的文件逐个当成单独的传输。
//
// 每个文件：问大小和修改时间 → write_begin → 一段段“这边读、那边写” → write_end。段可以乱序到，好几段同时在路上，
// 不用等上一段回来（隔着公网来回 100 毫秒时，一段一等只有 2 MB/s）。同时在路上的段数按来回快慢自己调：
// 快就加，慢就减，线路慢时不把画面和点文件夹的请求堵在后面，也不会一段等到超时。
// 源文件传到一半被改了就停下说明，不拼出一个半新半旧的文件。
#pragma once

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QTimer>

#include <memory>

#include "filebackend.h"

namespace meridiandesk::app {

  /// 传输列表，新的在下。
  class TransferQueue: public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY changed)
    /// 还没完的有几个（等着的、在传的、暂停的）：断开前据此提醒
    Q_PROPERTY(int unfinished READ unfinished NOTIFY changed)

  public:
    enum Role { Id = Qt::UserRole + 1, Name, IsFolder, ToRemote, State, StateText, Progress, SizeText, FromText, ToText };
    /// 一行的状态；QML 里用 State 角色的字符串
    enum class Step { Waiting, Running, Paused, Done, Failed };

    /// 要传的一个东西
    struct Source {
      QString path, name;
      bool folder = false;
      qint64 size = 0;
    };

    /// 两边的磁盘都要比本对象活得长
    TransferQueue(FileBackend *local, FileBackend *remote, QObject *parent = nullptr);
    /// 丢掉所有任务，不再给两边发东西
    ~TransferQueue() override;

    /// 排进去；dir 是对面的文件夹，空 = 「下载」
    void add(bool toRemote, const QList<Source> &sources, const QString &dir);

    /// 暂停一行；已经写过去的留着，接着传时不重来
    Q_INVOKABLE void pause(const QString &id);
    /// 暂停的接着传；没传成的重试（文件夹只重传没成的那几个）
    Q_INVOKABLE void resume(const QString &id);
    /// 停掉并从列表去掉，对面的半截文件删掉；已经传完的只是从列表去掉
    Q_INVOKABLE void cancel(const QString &id);
    /// 没完的全部暂停
    Q_INVOKABLE void pauseAll();
    Q_INVOKABLE void resumeAll();
    /// 停掉没完的；传完的留着
    Q_INVOKABLE void cancelAll();
    /// 去掉传完的、没传成的
    Q_INVOKABLE void clearFinished();
    /// 会话结束：全部丢掉，不再给对面发东西
    void drop();

    /// 以下三个是 QAbstractListModel 的
    int rowCount(const QModelIndex &parent = {}) const override;
    /// 同上
    QVariant data(const QModelIndex &index, int role) const override;
    /// 同上
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return int(m_jobs.size()); }
    /// 见 unfinished 属性
    int unfinished() const;

  signals:
    /// 行数或哪一行的状态变了
    void changed();
    /// 有东西落到了哪边的哪个文件夹：正看着它的面板刷新
    void landed(bool toRemote, const QString &dir);

  private:
    struct Item;
    struct Job;
    struct Task;
    using JobPtr = std::shared_ptr<Job>;
    using TaskPtr = std::shared_ptr<Task>;

    FileBackend *from(const Job &j) const { return j_toRemote(j) ? m_local : m_remote; }
    FileBackend *to(const Job &j) const { return j_toRemote(j) ? m_remote : m_local; }
    /// Job 在 .cpp 里才有定义，头文件里问不到它的方向
    static bool j_toRemote(const Job &j);

    /// 做一次操作；连不上、对方锁屏时过一会儿原样再做，别的结果交给 done。任务已经停了就不调
    void ask(const JobPtr &job, FileBackend *where, const pb::FileCall &c, FileBackend::Done done);
    /// 有空位就开新文件、发新的段
    void pump();
    /// 列出文件夹里的文件，边列边传
    void scan(const JobPtr &job);
    /// 开始传队首的一个文件
    void start(const JobPtr &job);
    /// 问大小、在对面建半截文件
    void begin(const TaskPtr &t);
    /// 读一段、写一段
    void sendChunk(const TaskPtr &t);
    /// 全写完了，让对面改成正式名字
    void end(const TaskPtr &t);
    /// 一个文件传完或没传成（code 非空）
    void close(const TaskPtr &t, const QString &code, const QString &detail = {});
    /// 整行没法继续
    void fail(const JobPtr &job, const QString &code, const QString &detail);
    /// 一行里的文件都有结果了就定下这一行的结果
    void finishIfDone(const JobPtr &job);
    /// 停掉一行正在传的文件，删对面的半截；没传完的记进 unsent
    void stopTasks(const JobPtr &job);
    /// 让对面删掉半截文件
    void abortOn(const Job &job, const QString &transferId);
    /// 送一条不等结果的话，这次会话（era）里没送到就隔两秒再送
    void tell(FileBackend *where, const pb::FileCall &c, int era);
    /// 按一段来回的毫秒数调同时在路上的段数
    void paced(qint64 ms);
    /// 每隔一会儿算速度、刷新在传的几行
    void tick();
    /// 按编号找一行；没有为空
    JobPtr find(const QString &id) const;
    /// 这一行的样子变了
    void touch(const JobPtr &job);
    /// 从列表去掉一行
    void remove(const JobPtr &job);

    FileBackend *m_local, *m_remote;
    QList<JobPtr> m_jobs;
    QList<TaskPtr> m_tasks;
    int m_inflight = 0;  // 在路上的段
    int m_window = 4;  // 最多同时几段在路上
    int m_era = 0;  // 第几次会话：上一次会话没送到的“不写了”不再重发
    int m_turn = 0;  // 发段时从哪个文件轮起
    QTimer m_tick;  // 算速度、刷新进度
    QElapsedTimer m_sinceTick;
  };

}  // namespace meridiandesk::app
