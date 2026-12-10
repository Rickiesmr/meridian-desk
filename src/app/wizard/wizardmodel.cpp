// 首次向导视图模型的实现（wizardmodel.h）。
#include "wizardmodel.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QTimer>
#include <QUrl>

namespace onedesk::app {

  namespace {
    constexpr int resubscribeMs = 1000;  // 同 DevicesModel：组网服务重启一两秒内回来
    constexpr int loginTimeoutMs = 5 * 60 * 1000;  // 原型：5 分钟内没在浏览器里完成授权就算没完成，让用户重试

    QString tr(const char *s) {
      return QCoreApplication::translate("wizard", s);
    }
  }  // namespace

  WizardModel::WizardModel(QObject *parent):
      QObject(parent) {
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(loginTimeoutMs);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
      if (m_waiting && !m_account.loggedIn()) {
        m_waiting = false;
        m_loginError = tr("登录没完成：浏览器里的授权被取消了，或者 5 分钟内没有完成。可以再试一次");
        emit changed();
      }
    });
    subscribe();
  }

  void WizardModel::subscribe() {
    m_stream = ipc().WatchAccount(pb::Empty());
    auto *stream = m_stream.get();
    connect(stream, &QGrpcServerStream::messageReceived, this, [this, stream] {
      if (auto a = stream->read<pb::Account>()) {
        m_account = *a;
        m_known = true;
        if (m_account.loggedIn()) {
          m_waiting = false;
          m_loginError.clear();
        } else if (!m_account.loginError().isEmpty()) {
          m_waiting = false;
          m_loginError = codeText(m_account.loginError());
        }
        emit changed();
      }
    });
    connect(stream, &QGrpcServerStream::finished, this, [this](const QGrpcStatus &) {
      QTimer::singleShot(resubscribeMs, this, [this] { subscribe(); });
    });
  }

  WizardModel::LoginState WizardModel::loginState() const {
    if (m_account.loggedIn()) {
      return Ok;
    }
    if (m_waiting) {
      return Waiting;
    }
    return m_loginError.isEmpty() ? Idle : Failed;
  }

  void WizardModel::login() {
    m_loginError.clear();
    m_waiting = true;
    m_timeout.start();
    emit changed();
    whenDone(ipc().Login(pb::Empty()), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = status.isOk() ? reply->read<pb::LoginReply>() : std::nullopt;
      if (!r || r->authUrl().isEmpty()) {
        m_waiting = false;
        m_loginError = tr("没拿到登录地址：连不上本机的Meridian Desk服务，或这台电脑上不了网");
        emit changed();
        return;
      }
      m_url = r->authUrl();
      reopen();
    });
  }

  void WizardModel::reopen() {
    if (!m_url.isEmpty()) {
      QDesktopServices::openUrl(QUrl(m_url));
    }
  }

}  // namespace onedesk::app
