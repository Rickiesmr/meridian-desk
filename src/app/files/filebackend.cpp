// FileBackend 两种实现（filebackend.h，R-047）。
#include "filebackend.h"

#include <QFileInfo>
#include <QGrpcHttp2Channel>
#include <QPointer>

#include "../ipc/ipcclient.h"
#include "filestore.h"

namespace meridiandesk::app {

  LocalFiles::LocalFiles(QObject *parent):
      FileBackend(parent), m_worker(new QObject), m_store(new FileStore) {
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.setObjectName(QStringLiteral("files-local"));
    m_thread.start();
  }

  LocalFiles::~LocalFiles() {
    m_thread.quit();
    m_thread.wait();
    delete m_store;  // 线程停了才删：析构里要删半截文件
  }

  void LocalFiles::call(const pb::FileCall &c, Done done) {
    QMetaObject::invokeMethod(m_worker, [this, c, done = std::move(done)] {
      const pb::FileReply r = m_store->handle(c);
      // 析构先等线程停，所以这里的 this 一定还在；已经排进主线程的回调随 this 销毁一起作废
      QMetaObject::invokeMethod(this, [r, done] { done(r); });
    });
  }

  void LocalFiles::look(const QStringList &paths, std::function<void(const QList<pb::FileEntry> &)> done) {
    QMetaObject::invokeMethod(m_worker, [this, paths, done = std::move(done)] {
      QList<pb::FileEntry> all;
      for (const QString &path : paths) {
        pb::FileEntry e;
        e.setPath(path);
        e.setName(path.section(u'/', -1));
        e.setKind(QStringLiteral("file"));
        // \\服务器\共享 一眼都不看（filestore.h），照样排进列表，由读的那一步说为什么不行
        if (!path.startsWith(u"//")) {
          const QFileInfo f(path);
          if (!f.exists()) {
            continue;
          }
          e.setKind(f.isDir() ? QStringLiteral("dir") : QStringLiteral("file"));
          e.setSize(f.isDir() ? 0 : quint64(f.size()));
        }
        all << e;
      }
      QMetaObject::invokeMethod(this, [all, done] { done(all); });
    });
  }

  namespace {
    /// RemoteFiles 的工作线程里那一半：自己的客户端和连接
    class Remote: public QObject {
    public:
      pb::MeridianDesk::Client &client() {
        if (!m_client) {
          m_client = new pb::MeridianDesk::Client(this);
          reset();
        }
        return *m_client;
      }

      /// 组网服务重启后旧连接到不了它（同 resetIpcChannel）：没有别的请求在路上时换一条
      void lost() {
        if (m_busy == 0) {
          reset();
        }
      }

      int m_busy = 0;  // 在路上的请求数

    private:
      void reset() { m_client->attachChannel(std::make_shared<QGrpcHttp2Channel>(QUrl(ipcUrl()))); }

      pb::MeridianDesk::Client *m_client = nullptr;
    };
  }  // namespace

  RemoteFiles::RemoteFiles(QObject *parent):
      FileBackend(parent), m_worker(new Remote) {
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.setObjectName(QStringLiteral("files-remote"));
    m_thread.start();
  }

  RemoteFiles::~RemoteFiles() {
    m_thread.quit();
    m_thread.wait();
  }

  void RemoteFiles::call(const pb::FileCall &c, Done done) {
    if (m_requestId.isEmpty()) {
      QMetaObject::invokeMethod(this, [done = std::move(done)] {
        pb::FileReply r;
        r.setCode(QStringLiteral("NOT_IN_SESSION"));
        done(r);
      }, Qt::QueuedConnection);  // 和正常情况一样，不在 call 里面就回
      return;
    }
    pb::FileCall call = c;
    call.setRequestId(m_requestId);
    auto *w = static_cast<Remote *>(m_worker);
    QMetaObject::invokeMethod(w, [this, w, call, done = std::move(done)] {
      ++w->m_busy;
      whenDone(w->client().DoFile(call), w, [this, w, done](QGrpcCallReply *reply, const QGrpcStatus &status) {
        --w->m_busy;
        pb::FileReply r;
        if (auto got = status.isOk() ? reply->read<pb::FileReply>() : std::nullopt) {
          r = *got;
        } else {
          r.setCode(QStringLiteral("UNAVAILABLE"));
          // 不能在旧连接的回调里换掉它（agentmodel.cpp 2026-12-11 崩过），等这次回调返回
          QMetaObject::invokeMethod(w, [w] { w->lost(); }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(this, [r, done] { done(r); });
      });
    });
  }

  pb::FileCall listCall(const QString &path) {
    pb::FileList q;
    q.setPath(path);
    pb::FileCall c;
    c.setList(q);
    return c;
  }

  pb::FileCall makeDirCall(const QString &parent, const QString &name) {
    pb::FileMakeDir q;
    q.setParent(parent);
    q.setName(name);
    pb::FileCall c;
    c.setMakeDir(q);
    return c;
  }

  pb::FileCall readCall(const QString &path, qint64 offset, qint64 length) {
    pb::FileRead q;
    q.setPath(path);
    q.setOffset(quint64(offset));
    q.setLength(quint32(length));
    pb::FileCall c;
    c.setRead(q);
    return c;
  }

}  // namespace meridiandesk::app
