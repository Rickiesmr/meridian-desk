// 首次向导视图模型的实现（wizardmodel.h）。
#include "wizardmodel.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QGuiApplication>
#include <QDesktopServices>
#include <QTimer>
#include <QUrl>

namespace meridiandesk::app {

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
        // 组网还在启动（升级、重启后头几秒）时不算“知道了”：这时没登录不代表要登录，弹首次向导就是误报
        m_known = m_account.loggedIn() || !m_account.starting();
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
    m_url.clear();  // 每次重新要：上一次的地址可能已经过期
    m_browserFailed = false;
    m_waiting = true;
    m_timeout.start();
    m_deadline = QDateTime::currentMSecsSinceEpoch() + loginTimeoutMs;
    const int seq = ++m_loginSeq;
    emit changed();
    whenDone(ipc().Login(pb::Empty()), this, [this, seq](QGrpcCallReply *reply, const QGrpcStatus &status) {
      if (!m_waiting || seq != m_loginSeq) {
        return;  // 回复到之前已经点了「取消」（或取消后又点了一次登录）：这个旧回复不打开浏览器
      }
      auto r = status.isOk() ? reply->read<pb::LoginReply>() : std::nullopt;
      if (!r || r->authUrl().isEmpty()) {
        m_waiting = false;
        m_loginError = tr("没拿到登录地址：连不上本机的 Meridian Desk 服务，或这台电脑上不了网");
        emit changed();
        return;
      }
      m_url = r->authUrl();
      emit changed();
      reopen();
    });
  }

  void WizardModel::reopen() {
    if (!m_url.isEmpty()) {
      // openUrl 只在系统根本交不出去时报 false；浏览器开了却在别的桌面、被挡在后面的情况它看不出，
      // 所以等待页无论如何都把链接和「复制登录链接」摆着，这里只决定要不要把话说重
      m_browserFailed = !QDesktopServices::openUrl(QUrl(m_url));
      emit changed();
    }
  }

  void WizardModel::cancelLogin() {
    m_waiting = false;
    m_timeout.stop();
    m_loginError.clear();
    emit changed();
  }

  void WizardModel::logout() {
    if (m_logoutBusy) {
      return;
    }
    m_logoutBusy = true;
    m_logoutError.clear();
    emit changed();
    whenDone(ipc().Logout(pb::Empty()), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      m_logoutBusy = false;
      auto r = status.isOk() ? reply->read<pb::Result>() : std::nullopt;
      if (!r) {
        m_logoutError = codeText(QStringLiteral("INTERNAL"));
      } else if (!r->code().isEmpty()) {
        m_logoutError = codeText(r->code());
      }
      emit changed();
      if (m_logoutError.isEmpty()) {
        emit loggedOut();
      }
    });
  }

  void WizardModel::copyLink() {
    if (!m_url.isEmpty()) {
      QGuiApplication::clipboard()->setText(m_url);
    }
  }

}  // namespace meridiandesk::app
