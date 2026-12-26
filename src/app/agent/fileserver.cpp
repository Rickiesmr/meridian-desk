// FileServer 的实现（fileserver.h，R-047）。
#include "fileserver.h"

#include <QDebug>
#include <QGrpcHttp2Channel>
#include <QTimer>

namespace meridiandesk::app {

  /// 工作线程里的那一半
  class FileServer::Worker: public QObject {
  public:
    explicit Worker(FileServer *owner):
        m_owner(owner) {}

    void subscribe() {
      m_stream.reset();
      if (!m_client) {
        m_client = new pb::MeridianDesk::Client(this);
      }
      // 每次都换新连接：组网服务重启后，旧连接上的订阅到不了它（agentmodel.cpp 2026-12-11）
      m_client->attachChannel(std::make_shared<QGrpcHttp2Channel>(QUrl(ipcUrl())));
      m_stream = m_client->ServeFileCalls(pb::Empty());
      auto *stream = m_stream.get();
      connect(stream, &QGrpcServerStream::messageReceived, this, [this, stream] {
        if (auto c = stream->read<pb::FileCall>()) {
          serve(*c);
        }
      });
      connect(stream, &QGrpcServerStream::finished, this, [this](const QGrpcStatus &status) {
        if (status.isOk()) {
          qInfo() << "meridiandesk: 有新的后台模式接管文件操作，这个不再领";  // 抢回来就会两个互相顶
          return;
        }
        clear();  // 组网服务重启过，或电脑前换了用户：会话在它那边已经没了，“会话结束”不会再来
        QTimer::singleShot(1000, this, [this] { subscribe(); });
      });
    }

  private:
    /// 删掉没写完的半截文件
    void clear() {
      pb::FileCall over;
      over.setSessionEnded(true);
      m_store.handle(over);
    }

    void serve(const pb::FileCall &c) {
      if (c.requestId() != m_session && !c.hasSessionEnded()) {
        clear();  // 上一次会话的“会话结束”可能没收到
        m_session = c.requestId();
        emit m_owner->used(m_session);  // 跨线程：主线程排队收
      }
      const pb::FileReply r = m_store.handle(c);
      if (c.hasSessionEnded()) {
        return;  // 没人等回复
      }
      if (!r.code().isEmpty()) {
        qInfo() << "meridiandesk: 文件操作没做成" << r.code();  // 不记文件名和路径
      }
      whenDone(m_client->AnswerFileCall(r), this, [](QGrpcCallReply *, const QGrpcStatus &) {});
    }

    FileServer *m_owner;
    pb::MeridianDesk::Client *m_client = nullptr;
    std::unique_ptr<QGrpcServerStream> m_stream;
    FileStore m_store;
    QString m_session;
  };

  FileServer::FileServer(QObject *parent):
      QObject(parent) {
    auto *w = new Worker(this);
    w->moveToThread(&m_thread);
    connect(&m_thread, &QThread::started, w, [w] { w->subscribe(); });
    connect(&m_thread, &QThread::finished, w, &QObject::deleteLater);
    m_thread.setObjectName(QStringLiteral("files-server"));
    m_thread.start();
  }

  FileServer::~FileServer() {
    m_thread.quit();
    m_thread.wait();
  }

}  // namespace meridiandesk::app
