// 控制端连接视图模型的实现（sessionmodel.h）。
#include "sessionmodel.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QSslCertificate>
#include <QThreadPool>

#include "backend/identitymanager.h"
#include "backend/nvcomputer.h"
#include "backend/nvhttp.h"

namespace onedesk::app {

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
    Prepared prepare(const pb::Grant &g) {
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
        QString info = http.getServerInfo(NvHTTP::NVLL_VERBOSE);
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
        computer->onedeskGrant = g.grantToken();  // 开流（/launch、/resume）时带上，补丁 client-skip-pin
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
      QObject(parent) {}

  void SessionModel::connectTo(const QString &deviceId, const QString &deviceName) {
    if (m_phase != Idle && m_phase != Failed) {
      return;
    }
    m_phase = Asking;
    m_deviceName = deviceName;
    m_requestId.clear();
    m_message.clear();
    m_secondsLeft = 0;
    m_queuePosition = 0;
    emit changed();

    pb::ConnectRequest req;
    req.setDeviceId(deviceId);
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
    } else if (u.hasRefused()) {
      fail(codeText(u.refused().code(), u.refused().detail()));
    } else if (u.hasEnded() && m_phase != Idle && m_phase != Failed) {
      // Idle：是我们自己关窗口断开的；Failed：握手失败后我们发的断开引来的回音，保留第一条原因
      // 会话结束：推流进程已被踢（Ended 在 Kicked 之后才发，design.md 第 4 步 F1），串流窗口自己会关
      fail(codeText(u.ended().code(), u.ended().detail()));
    }
  }

  void SessionModel::onGrant(const pb::Grant &g) {
    m_phase = Preparing;
    emit changed();
    QPointer<SessionModel> self(this);
    QThreadPool::globalInstance()->start([self, g] {
      Prepared p = prepare(g);
      QMetaObject::invokeMethod(QCoreApplication::instance(), [self, p] {
        if (!self || self->m_phase != Preparing) {
          delete p.computer;  // 期间取消了或会话已结束
          return;
        }
        if (!p.computer) {
          self->cancel();  // 已经放行：告诉对方结束会话，别让对方的提示条挂到放行码过期
          self->fail(p.error);
          return;
        }
        NvApp app = p.app;
        auto *session = new Session(p.computer, app);
        NvComputer *computer = p.computer;
        // Session 只借用 NvComputer：随 Session 一起释放（QML 用完 Session 后由垃圾回收删掉它）
        QObject::connect(session, &QObject::destroyed, [computer] {
          delete computer;
        });
        // 用户关了串流窗口：就是要断开，告诉组网服务结束会话（否则它按掉线处理，留 60 秒重连宽限，提示条也一直挂着）
        QObject::connect(session, &Session::sessionFinished, self, [self] {
          if (self->m_phase == Streaming) {
            self->cancel();
            self->m_phase = Idle;
            emit self->changed();
          }
        });
        self->m_session = session;
        self->m_phase = Streaming;
        emit self->changed();
        emit self->streamReady(app.name);
      });
    });
  }

  Session *SessionModel::takeSession() {
    Session *s = m_session;
    m_session = nullptr;
    return s;
  }

  void SessionModel::cancel() {
    if (m_requestId.isEmpty()) {
      return;
    }
    pb::RequestRef ref;
    ref.setRequestId(m_requestId);
    if (m_phase == Streaming || m_phase == Preparing) {  // 已放行就是结束会话，没放行才是撤回请求
      whenDone(ipc().Disconnect(ref), this, [](QGrpcCallReply *, const QGrpcStatus &) {});
    } else {
      whenDone(ipc().Cancel(ref), this, [](QGrpcCallReply *, const QGrpcStatus &) {});
    }
  }

  void SessionModel::dismiss() {
    if (m_phase == Failed) {
      m_phase = Idle;
      m_message.clear();
      emit changed();
    }
  }

  void SessionModel::fail(const QString &message) {
    m_phase = Failed;
    m_message = message;
    emit changed();
  }

}  // namespace onedesk::app
