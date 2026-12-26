// TransferQueue 的实现（transferqueue.h，R-047）。
#include "transferqueue.h"

#include <QSet>
#include <QUuid>

#include <algorithm>

#include "../ipc/ipcclient.h"
#include "filepane.h"

namespace meridiandesk::app {

  namespace {
    constexpr qint64 chunkBytes = 256 * 1024;  // 线路只有 100 KB/s 时一段也就两三秒，离 30 秒超时还远
    constexpr int maxWindow = 12;  // 12 段 = 3 MB 在路上，来回 100 毫秒能到 30 MB/s；加上列文件夹不超过对方收的 32 个
    constexpr int maxFiles = 6;  // 同时传几个文件：小文件多时时间都花在来回上，几个一起传才快
    constexpr int quickMs = 1500, slowMs = 4000;  // 一段来回比 quick 快就多发一段，比 slow 慢就减半
    constexpr int retryMs = 2000;
    constexpr int giveUpMs = 60000;  // 连不上多久算没传成，同断网重连的 60 秒（R-018）
    constexpr int tickMs = 500;

    /// 碰到这些，同一行里后面的文件也传不了，不一个个去试
    bool fatal(const QString &code) {
      static const QSet<QString> all {QStringLiteral("DISK_FULL"), QStringLiteral("NOT_IN_SESSION"), QStringLiteral("DIRECT_ONE_WAY"),
                                      QStringLiteral("VERSION_TOO_OLD"), QStringLiteral("UNAVAILABLE")};
      return all.contains(code);
    }
  }  // namespace

  /// 要传的一个文件
  struct TransferQueue::Item {
    QString src;
    QString rel;  // 相对目标文件夹的路径
    qint64 size = 0;  // 列文件夹时看到的大小，算总进度用
    bool again = false;  // 对方丢了半截、已经自动从头来过一次
  };

  /// 列表里的一行
  struct TransferQueue::Job {
    QString id, src, name, dir;
    bool toRemote = false, folder = false;
    Step step = Step::Waiting;
    QString error;  // 没传成的原因（第一个）
    QString stall;  // 正在等什么（连不上、对方锁屏），空 = 没在等
    QElapsedTimer stalled;  // 从什么时候起连不上
    QList<QPair<QString, QString>> dirs;  // 还没列的文件夹：源路径、相对路径
    QList<QPair<QString, QString>> missed;  // 没列成的文件夹，重试时再来
    QString lasting;  // 重试也解决不了的毛病（一个文件夹里太多），重试后照样写着，不能变成“传完了”
    bool scanning = false;
    QList<Item> items;  // 还没开始传的
    QList<Item> unsent;  // 没传成的，重试时再来
    int open = 0;  // 正在传的文件数
    qint64 total = 0, sent = 0, lastSent = 0;
    double speed = 0;  // 字节每秒
    bool gone = false;  // 取消了：还在路上的回复不理

    bool live() const { return step == Step::Waiting || step == Step::Running; }
  };

  /// 正在传的一个文件
  struct TransferQueue::Task {
    JobPtr job;
    Item item;
    QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    qint64 size = 0, modified = 0;
    qint64 next = 0, written = 0;
    bool ready = false;  // write_begin 回来了，可以发段
    bool ending = false;
    bool dead = false;
  };

  bool TransferQueue::j_toRemote(const Job &j) { return j.toRemote; }

  TransferQueue::TransferQueue(FileBackend *local, FileBackend *remote, QObject *parent):
      QAbstractListModel(parent), m_local(local), m_remote(remote) {
    m_tick.setInterval(tickMs);
    connect(&m_tick, &QTimer::timeout, this, &TransferQueue::tick);
  }

  TransferQueue::~TransferQueue() = default;

  // ---- 列表 ----

  void TransferQueue::add(bool toRemote, const QList<Source> &sources, const QString &dir) {
    if (sources.isEmpty()) {
      return;
    }
    beginInsertRows({}, count(), count() + int(sources.size()) - 1);
    for (const Source &s : sources) {
      auto job = std::make_shared<Job>();
      job->id = QUuid::createUuid().toString(QUuid::WithoutBraces);
      job->src = s.path;
      job->name = s.name;
      job->dir = dir;
      job->toRemote = toRemote;
      job->folder = s.folder;
      if (s.folder) {
        job->dirs << qMakePair(s.path, s.name);
      } else {
        job->items << Item {s.path, s.name, s.size};
        job->total = s.size;
      }
      m_jobs << job;
    }
    endInsertRows();
    emit changed();
    pump();
  }

  TransferQueue::JobPtr TransferQueue::find(const QString &id) const {
    const auto it = std::find_if(m_jobs.begin(), m_jobs.end(), [&](const JobPtr &j) { return j->id == id; });
    return it == m_jobs.end() ? nullptr : *it;
  }

  void TransferQueue::touch(const JobPtr &job) {
    if (const int row = int(m_jobs.indexOf(job)); row >= 0) {
      emit dataChanged(index(row), index(row));
    }
  }

  void TransferQueue::remove(const JobPtr &job) {
    const int row = int(m_jobs.indexOf(job));
    if (row < 0) {
      return;
    }
    job->gone = true;
    beginRemoveRows({}, row, row);
    m_jobs.removeAt(row);
    endRemoveRows();
    emit changed();
  }

  void TransferQueue::pause(const QString &id) {
    if (const auto j = find(id); j && j->live()) {
      j->step = Step::Paused;  // 已经在路上的段照常收完，不再发新的
      j->speed = 0;
      touch(j);
      emit changed();
      pump();
    }
  }

  void TransferQueue::resume(const QString &id) {
    const auto j = find(id);
    if (!j || (j->step != Step::Paused && j->step != Step::Failed)) {
      return;
    }
    if (j->step == Step::Failed) {
      j->items = j->unsent + j->items;
      j->unsent.clear();
      j->dirs = j->missed + j->dirs;
      j->missed.clear();
      j->error = j->lasting;
      if (!j->folder && j->items.isEmpty()) {  // 还没开始就没传成的
        j->items << Item {j->src, j->name, j->total};
      }
    }
    j->stall.clear();
    j->step = j->open > 0 ? Step::Running : Step::Waiting;  // 有传到一半的就接着传，不是在等
    touch(j);
    emit changed();
    pump();
    finishIfDone(j);
  }

  void TransferQueue::cancel(const QString &id) {
    if (const auto j = find(id)) {
      stopTasks(j);
      remove(j);
      pump();
    }
  }

  void TransferQueue::pauseAll() {
    const auto jobs = m_jobs;
    for (const auto &j : jobs) {
      pause(j->id);
    }
  }

  void TransferQueue::resumeAll() {
    const auto jobs = m_jobs;
    for (const auto &j : jobs) {
      resume(j->id);
    }
  }

  void TransferQueue::cancelAll() {
    const auto jobs = m_jobs;
    for (const auto &j : jobs) {
      if (j->step != Step::Done) {
        cancel(j->id);
      }
    }
  }

  void TransferQueue::clearFinished() {
    const auto jobs = m_jobs;
    for (const auto &j : jobs) {
      if (j->step == Step::Done || j->step == Step::Failed) {
        cancel(j->id);
      }
    }
  }

  void TransferQueue::drop() {
    ++m_era;
    for (const auto &t : std::as_const(m_tasks)) {
      t->dead = true;
      if (!t->job->toRemote) {
        abortOn(*t->job, t->id);  // 本机的半截自己删；对面的由它的组网服务叫后台模式删
      }
    }
    m_tasks.clear();
    beginResetModel();
    for (const auto &j : std::as_const(m_jobs)) {
      j->gone = true;
    }
    m_jobs.clear();
    endResetModel();
    m_tick.stop();
    m_window = 4;
    emit changed();
  }

  int TransferQueue::unfinished() const {
    return int(std::count_if(m_jobs.begin(), m_jobs.end(), [](const JobPtr &j) { return j->live() || j->step == Step::Paused; }));
  }

  // ---- 传 ----

  void TransferQueue::ask(const JobPtr &job, FileBackend *where, const pb::FileCall &c, FileBackend::Done done) {
    where->call(c, [this, job, where, c, done = std::move(done)](const pb::FileReply &r) {
      const bool offline = r.code() == u"UNAVAILABLE", locked = r.code() == u"HOST_LOCKED";
      if ((offline || locked) && !job->gone && job->step != Step::Failed) {
        if (!offline || job->stall.isEmpty()) {
          job->stalled.start();
        }
        job->stall = locked ? tr("对方锁屏了，解锁后接着传") : tr("连不上对方，正在重试");
        job->speed = 0;
        touch(job);
        if (locked || job->stalled.elapsed() < giveUpMs) {
          QTimer::singleShot(retryMs, this, [this, job, where, c, done, r] {
            if (job->gone) {
              done(r);  // 等的时候取消了：再发就会在对面（甚至下一次会话的电脑上）多建一个空文件夹
            } else {
              ask(job, where, c, done);
            }
          });
          return;
        }
      } else if (!job->stall.isEmpty() && r.code().isEmpty() && where == m_remote) {
        job->stall.clear();
        touch(job);
      }
      done(r);
    });
  }

  void TransferQueue::pump() {
    int files = 0;
    for (const auto &t : std::as_const(m_tasks)) {
      files += t->job->live() ? 1 : 0;  // 暂停的不占位置
    }
    const auto jobs = m_jobs;
    for (const auto &j : jobs) {
      if (!j->live()) {
        continue;
      }
      if (!j->scanning && !j->dirs.isEmpty()) {
        scan(j);
      }
      while (files < maxFiles && !j->items.isEmpty()) {
        start(j);
        ++files;
      }
    }
    // 几个文件轮着发，一个大文件不会把后面的小文件挡住
    for (int idle = 0; m_inflight < m_window && !m_tasks.isEmpty() && idle < m_tasks.size();) {
      const TaskPtr t = m_tasks.at(m_turn++ % m_tasks.size());
      if (t->ready && !t->dead && t->job->live() && t->next < t->size) {
        sendChunk(t);
        idle = 0;
      } else {
        ++idle;
      }
    }
    const bool busy = std::any_of(m_jobs.begin(), m_jobs.end(), [](const JobPtr &j) { return j->live(); });
    if (busy && !m_tick.isActive()) {
      m_sinceTick.start();
      m_tick.start();
    } else if (!busy) {
      m_tick.stop();
    }
  }

  void TransferQueue::scan(const JobPtr &job) {
    job->scanning = true;
    job->step = Step::Running;
    const auto [src, rel] = job->dirs.takeFirst();
    const auto trouble = [this, job, src, rel](const pb::FileReply &r) {
      job->scanning = false;
      if (job->gone) {
        return;
      }
      if (fatal(r.code())) {
        job->dirs.prepend(qMakePair(src, rel));  // 重试时从这个文件夹接着列
        fail(job, r.code(), r.detail());
        return;
      }
      job->missed << qMakePair(src, rel);
      if (job->error.isEmpty()) {
        job->error = codeText(r.code(), r.detail());  // 这个文件夹看不了，别的照传
      }
      pump();
      finishIfDone(job);
    };
    // 先在对面建好：空文件夹也要过去
    ask(job, to(*job), makeDirCall(job->dir, rel), [this, job, src, rel, trouble](const pb::FileReply &made) {
      if (job->gone || !made.code().isEmpty()) {
        trouble(made);
        return;
      }
      ask(job, from(*job), listCall(src), [this, job, rel, trouble](const pb::FileReply &r) {
        if (job->gone || !r.code().isEmpty()) {
          trouble(r);
          return;
        }
        for (const pb::FileEntry &e : r.entries()) {
          const QString path = rel + u'/' + e.name();
          if (e.kind() == u"dir") {
            job->dirs << qMakePair(e.path(), path);
          } else {
            job->items << Item {e.path(), path, qint64(e.size())};
            job->total += qint64(e.size());
          }
        }
        if (r.truncated()) {
          job->lasting = tr("有的文件夹里超过 5000 项，后面的没传：先压缩成一个文件再传");
          if (job->error.isEmpty()) {
            job->error = job->lasting;
          }
        }
        job->scanning = false;
        pump();
        finishIfDone(job);
      });
    });
  }

  void TransferQueue::start(const JobPtr &job) {
    auto t = std::make_shared<Task>();
    t->job = job;
    t->item = job->items.takeFirst();
    ++job->open;
    job->step = Step::Running;
    m_tasks << t;
    touch(job);
    // 先问一次此刻的大小和修改时间：排队排了半天，和选的时候可能已经不一样
    ask(job, from(*job), readCall(t->item.src, 0, 0), [this, t](const pb::FileReply &r) {
      if (t->dead) {
        return;
      }
      if (!r.code().isEmpty()) {
        close(t, r.code(), r.detail());
        return;
      }
      t->size = qint64(r.size());
      t->modified = r.modifiedMs();
      t->job->total += t->size - t->item.size;
      t->item.size = t->size;
      begin(t);
    });
  }

  void TransferQueue::begin(const TaskPtr &t) {
    pb::FileWriteBegin q;
    q.setTransferId(t->id);
    q.setDir(t->job->dir);
    q.setName(t->item.rel);
    q.setSize(quint64(t->size));
    pb::FileCall c;
    c.setWriteBegin(q);
    ask(t->job, to(*t->job), c, [this, t](const pb::FileReply &r) {
      if (t->dead) {
        abortOn(*t->job, t->id);  // 取消的消息可能比这个先到，对面又建了一个半截
        return;
      }
      if (!r.code().isEmpty()) {
        close(t, r.code(), r.detail());
        return;
      }
      t->ready = true;
      if (t->size == 0) {
        end(t);
      } else {
        pump();
      }
    });
  }

  void TransferQueue::sendChunk(const TaskPtr &t) {
    const qint64 offset = t->next, length = std::min(chunkBytes, t->size - offset);
    t->next += length;
    ++m_inflight;
    const auto clock = std::make_shared<QElapsedTimer>();
    clock->start();
    const auto over = [this, t](const pb::FileReply &r) {
      --m_inflight;
      if (!t->dead && !r.code().isEmpty()) {
        close(t, r.code(), r.detail());
      }
      pump();
    };
    ask(t->job, from(*t->job), readCall(t->item.src, offset, length), [this, t, offset, length, clock, over](const pb::FileReply &got) {
      if (t->dead || !got.code().isEmpty()) {
        over(got);
        return;
      }
      if (qint64(got.size()) != t->size || got.modifiedMs() != t->modified || got.data().size() != length) {
        pb::FileReply changed;
        changed.setCode(QStringLiteral("SOURCE_CHANGED"));
        over(changed);
        return;
      }
      pb::FileWrite q;
      q.setTransferId(t->id);
      q.setOffset(quint64(offset));
      q.setData(got.data());
      pb::FileCall c;
      c.setWrite(q);
      ask(t->job, to(*t->job), c, [this, t, length, clock, over](const pb::FileReply &r) {
        paced(clock->elapsed());
        if (!t->dead && r.code().isEmpty()) {
          t->written += length;
          t->job->sent += length;
          if (t->written == t->size) {
            end(t);
          }
        }
        over(r);
      });
    });
  }

  void TransferQueue::paced(qint64 ms) {
    if (ms > slowMs) {
      m_window = std::max(1, m_window / 2);
    } else if (ms < quickMs) {
      m_window = std::min(maxWindow, m_window + 1);
    }
  }

  void TransferQueue::end(const TaskPtr &t) {
    t->ending = true;
    pb::FileWriteEnd q;
    q.setTransferId(t->id);
    q.setModifiedMs(t->modified);
    pb::FileCall c;
    c.setWriteEnd(q);
    ask(t->job, to(*t->job), c, [this, t](const pb::FileReply &r) {
      if (!t->dead) {
        close(t, r.code(), r.detail());
      }
    });
  }

  void TransferQueue::close(const TaskPtr &t, const QString &code, const QString &detail) {
    const JobPtr job = t->job;
    if (code.isEmpty()) {
      t->dead = true;
      m_tasks.removeOne(t);
      --job->open;
    } else if (fatal(code)) {
      fail(job, code, detail);
      return;
    } else {
      t->dead = true;
      m_tasks.removeOne(t);
      --job->open;
      job->sent -= t->written;
      abortOn(*job, t->id);
      if (code == u"TRANSFER_LOST" && !t->item.again) {
        t->item.again = true;  // 对方的后台模式重启过，半截没了：从头来一次
        job->items.prepend(t->item);
      } else {
        job->unsent << t->item;
        if (job->error.isEmpty()) {
          job->error = codeText(code, detail);
        }
      }
    }
    pump();
    finishIfDone(job);
  }

  void TransferQueue::stopTasks(const JobPtr &job) {
    const auto tasks = m_tasks;
    for (const auto &t : tasks) {
      if (t->job == job) {
        t->dead = true;
        m_tasks.removeOne(t);
        job->sent -= t->written;
        job->unsent << t->item;
        abortOn(*job, t->id);
      }
    }
    job->open = 0;
  }

  void TransferQueue::abortOn(const Job &job, const QString &transferId) {
    pb::FileAbort q;
    q.setTransferId(transferId);
    pb::FileCall c;
    c.setAbort(q);
    tell(to(job), c, m_era);
  }

  void TransferQueue::tell(FileBackend *where, const pb::FileCall &c, int era) {
    where->call(c, [this, where, c, era](const pb::FileReply &r) {
      // 断网、锁屏时送不到就一直重发：不送到，对面的半截文件要留到会话结束，窗口里又看不见它
      if (era == m_era && (r.code() == u"UNAVAILABLE" || r.code() == u"HOST_LOCKED")) {
        QTimer::singleShot(retryMs, this, [this, where, c, era] {
          if (era == m_era) {
            tell(where, c, era);
          }
        });
      }
    });
  }

  void TransferQueue::fail(const JobPtr &job, const QString &code, const QString &detail) {
    if (job->step == Step::Failed) {
      return;
    }
    stopTasks(job);
    job->step = Step::Failed;
    job->error = codeText(code, detail);
    job->stall.clear();
    job->speed = 0;
    touch(job);
    emit changed();
    pump();
  }

  void TransferQueue::finishIfDone(const JobPtr &job) {
    if (job->gone || job->open > 0 || job->scanning || !job->dirs.isEmpty() || !job->items.isEmpty() || !(job->live() || job->step == Step::Paused)) {
      return;
    }
    job->step = job->error.isEmpty() ? Step::Done : Step::Failed;
    job->speed = 0;
    touch(job);
    emit changed();
    emit landed(job->toRemote, job->dir);
    pump();  // 没有别的在传就停掉计时
  }

  void TransferQueue::tick() {
    const double seconds = std::max<qint64>(1, m_sinceTick.restart()) / 1000.0;
    for (const auto &j : std::as_const(m_jobs)) {
      if (!j->live()) {
        continue;
      }
      const double now = std::max<qint64>(0, j->sent - j->lastSent) / seconds;
      j->speed = j->speed <= 0 ? now : j->speed * 0.7 + now * 0.3;  // 一跳一跳的数字没法看
      j->lastSent = j->sent;
      touch(j);
    }
  }

  // ---- 给界面 ----

  int TransferQueue::rowCount(const QModelIndex &parent) const {
    return parent.isValid() ? 0 : count();
  }

  QVariant TransferQueue::data(const QModelIndex &index, int role) const {
    if (!index.isValid() || index.row() >= m_jobs.size()) {
      return {};
    }
    const Job &j = *m_jobs.at(index.row());
    const double part = j.total > 0 ? std::clamp(double(j.sent) / double(j.total), 0.0, 1.0) : 0;
    const int percent = int(part * 100);  // 往下取整：没传完不写 100%
    switch (role) {
      case Id:
        return j.id;
      case Name:
        return j.name;
      case IsFolder:
        return j.folder;
      case ToRemote:
        return j.toRemote;
      case State: {
        static const char *names[] = {"waiting", "running", "paused", "done", "failed"};
        return QString::fromLatin1(names[int(j.step)]);
      }
      case StateText:
        if (!j.stall.isEmpty() && j.live()) {
          return j.stall;
        }
        switch (j.step) {
          case Step::Waiting:
            return tr("等待中");
          case Step::Running:
            return j.speed >= 1 ? tr("%1%　%2/秒").arg(percent).arg(sizeText(qint64(j.speed))) : tr("%1%").arg(percent);
          case Step::Paused:
            return tr("已暂停　%1%").arg(percent);
          case Step::Done:
            return tr("已完成");
          case Step::Failed:
            return j.unsent.size() > 1 ? tr("%1 个没传成：%2").arg(j.unsent.size()).arg(j.error) : j.error;
        }
        return {};
      case Progress:
        return j.step == Step::Done ? 1.0 : part;
      case SizeText:
        return sizeText(j.total);
      case FromText:
        return FilePane::displayPath(j.src);
      case ToText:
        return j.dir.isEmpty() ? tr("下载") : FilePane::displayPath(j.dir);
      default:
        return {};
    }
  }

  QHash<int, QByteArray> TransferQueue::roleNames() const {
    return {{Id, "jobId"}, {Name, "name"}, {IsFolder, "isFolder"}, {ToRemote, "toRemote"}, {State, "step"}, {StateText, "stateText"},
            {Progress, "progress"}, {SizeText, "sizeText"}, {FromText, "fromText"}, {ToText, "toText"}};
  }

}  // namespace meridiandesk::app
