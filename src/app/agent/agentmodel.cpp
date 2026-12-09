// 后台模式视图模型的实现（agentmodel.h）。
#include "agentmodel.h"

#include <QDebug>
#include <QTimer>

namespace onedesk::app {

  namespace {
    constexpr int resubscribeMs = 1000;  // 同 DevicesModel：组网服务重启一两秒内回来
  }

  AgentModel::AgentModel(QObject *parent):
      QObject(parent) {
    subscribe();
  }

  void AgentModel::subscribe() {
    m_stream = ipc().WatchHost(pb::Empty());
    auto *stream = m_stream.get();
    connect(stream, &QGrpcServerStream::messageReceived, this, [this, stream] {
      if (auto e = stream->read<pb::HostEvent>()) {
        onEvent(*e);
      }
    });
    connect(stream, &QGrpcServerStream::finished, this, [this](const QGrpcStatus &status) {
      qInfo() << "onedesk: 后台模式事件流断开" << status.message();
      // 组网服务不在了：它重启后会话已不存在（推流进程按 F2 停推），提示条跟着收起
      hide();
      QTimer::singleShot(resubscribeMs, this, [this] { subscribe(); });
    });
  }

  void AgentModel::onEvent(const pb::HostEvent &e) {
    if (e.hasShowBanner()) {
      const pb::Banner &b = e.showBanner();
      qInfo() << "onedesk: 后台模式收到提示条" << b.requestId();
      m_requestId = b.requestId();
      m_who = b.who();
      m_fromDevice = b.fromDevice();
      m_since = b.since();
      m_reconnecting = b.reconnecting();
      m_showSeq = b.showSeq();
      m_clip.setRequestId(m_requestId);
      emit changed();
      emit drawRequested();
    } else if (e.hasHideBannerReason()) {
      hide();
    } else if (e.hasClipboard() && !m_requestId.isEmpty()) {
      m_clip.write(e.clipboard().text());  // 内容不进日志
    }
  }

  void AgentModel::hide() {
    if (!m_requestId.isEmpty()) {
      m_requestId.clear();
      m_clip.setRequestId({});
      m_reconnecting = false;
      emit changed();
    }
  }

  void AgentModel::bannerShown() {
    const QString key = m_requestId + QLatin1Char('/') + QString::number(m_showSeq);
    if (m_requestId.isEmpty() || m_reported.contains(key)) {
      return;
    }
    m_reported.insert(key);
    qInfo() << "onedesk: 提示条已显示，回报组网服务" << key;
    pb::BannerShownReport report;
    report.setRequestId(m_requestId);
    report.setShowSeq(m_showSeq);
    whenDone(ipc().ReportBannerShown(report), this, [](QGrpcCallReply *, const QGrpcStatus &) {});
  }

  void AgentModel::endSession() {
    whenDone(ipc().EndHostedSession(pb::Empty()), this, [](QGrpcCallReply *, const QGrpcStatus &) {});
  }

}  // namespace onedesk::app
