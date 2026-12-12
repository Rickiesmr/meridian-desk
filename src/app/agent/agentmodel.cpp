// 后台模式视图模型的实现（agentmodel.h）。
#include "agentmodel.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QMimeData>
#include <QProcess>
#include <QTimer>
#include <QUrl>

namespace meridiandesk::app {

  namespace {
    constexpr int resubscribeMs = 1000;  // 同 DevicesModel：组网服务重启一两秒内回来
  }

  AgentModel::AgentModel(QObject *parent):
      QObject(parent) {
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &AgentModel::onClipboard);
    subscribe();
  }

  void AgentModel::onClipboard() {
    // 只在会话中：平时复制的文件和控制者无关。复制的是文字时由 ClipboardSync 推文字；文件只放上清单，控制端点了下载才发
    if (m_requestId.isEmpty()) {
      return;
    }
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime || !mime->hasUrls()) {
      return;
    }
    QVariantList urls;
    for (const QUrl &u : mime->urls()) {
      if (u.isLocalFile()) {
        urls << u;
      }
    }
    if (!urls.isEmpty()) {
      qInfo() << "meridiandesk: 会话中本机复制了文件，放上给控制端下载，个数" << urls.size();  // 不记文件名
      m_shelf.add(urls);
    }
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
      qInfo() << "meridiandesk: 后台模式事件流断开" << status.message();
      // 组网服务不在了：它重启后会话已不存在（推流进程按 F2 停推），提示条跟着收起
      hide();
      if (!m_asks.isEmpty()) {  // 组网服务重启后请求都没了（控制端会看到连接断开）
        m_asks.clear();
        emit askChanged();
      }
      // 换一条新连接再订阅：2026-12-11 组网服务重启（升级）后，后台模式在旧连接上重订阅一直没到达服务（服务那边一条
      // 订阅记录都没有），提示条就再也画不出来。主界面不需要：升级时它会被关掉、装完重开。
      // 换连接要等这次回调返回以后：在旧连接的流还在发 finished 时就换掉连接，旧连接被释放、流还在用它，
      // 后台模式断线 4 秒后就崩溃（2026-12-11 开发机实测，崩在 Qt6Core）。先放掉旧的流，再换连接、重新订阅
      QTimer::singleShot(resubscribeMs, this, [this] {
        m_stream.reset();
        resetIpcChannel();
        subscribe();
      });
    });
  }

  void AgentModel::onEvent(const pb::HostEvent &e) {
    if (e.hasShowBanner()) {
      const pb::Banner &b = e.showBanner();
      qInfo() << "meridiandesk: 后台模式收到提示条" << b.requestId();
      m_requestId = b.requestId();
      m_who = b.who();
      m_fromDevice = b.fromDevice();
      m_since = b.since();
      m_reconnecting = b.reconnecting();
      m_showSeq = b.showSeq();
      m_clip.setRequestId(m_requestId);
      m_shelf.setRequestId(m_requestId);  // 同一次会话重发提示条时不变，不清空
      emit changed();
      emit drawRequested();
    } else if (e.hasHideBannerReason()) {
      hide();
    } else if (e.hasFileOffers()) {
      // 只认提示条上那次会话的（会话结束时组网服务发一份空的，编号是刚结束那次）
      m_offers = e.fileOffers().requestId() == m_requestId ? e.fileOffers().offers() : QList<pb::FileOffer>();
      qInfo() << "meridiandesk: 后台模式收到控制端放上来的文件清单，个数" << m_offers.size();
      emit changed();
    } else if (e.hasFileWanted()) {
      m_shelf.serve(e.fileWanted());  // 控制端点了下载本机复制的文件（R-035 反方向）：按块推过去；不是这次会话的它不理
    } else if (e.hasClipboard() && !m_requestId.isEmpty()) {
      if (!e.clipboard().image().isEmpty()) {
        m_clip.writeImage(e.clipboard().image());
      } else {
        m_clip.write(e.clipboard().text());  // 内容不进日志
      }
    } else if (e.hasAskQueue()) {
      m_asks = e.askQueue().asks();
      qInfo() << "meridiandesk: 后台模式允许请求队列" << m_asks.size();
      emit askChanged();
    } else if (e.hasNotice()) {
      const pb::Notice &n = e.notice();
      qInfo() << "meridiandesk: 后台模式弹通知" << n.kind();
      // 只有快过期的 target 是网址；掉线的 target 是设备编号，后台模式没有设备列表可跳，不给按钮
      QString title = n.title();
      // 旧版组网服务仍可能在更新通知中下发工作名（R-023）。
      if (n.kind() == QStringLiteral("update") && title.startsWith(QStringLiteral("一体远控 "))) {
        title.replace(0, QStringLiteral("一体远控").size(), QStringLiteral("Meridian Desk"));
      }
      emit noticeArrived(n.kind(), title, n.text(), n.kind() == QStringLiteral("key_expiry") ? n.target() : QString());
    } else if (e.hasPinRequested()) {
      // 组网服务只推本机主人自己的 iPhone（别人的直接拒绝）；PIN 在主界面本机设置里输，后台模式只提醒（K-11 设计补充第 3 条）
      emit noticeArrived(QStringLiteral("pin"), tr("「%1」在请求配对").arg(e.pinRequested().clientName()),
                         tr("打开Meridian Desk，在「本机设置 → iPhone 配对」里输入 iPhone 上显示的 4 位 PIN。"), QString());
    }
  }

  void AgentModel::hide() {
    if (!m_requestId.isEmpty()) {
      m_requestId.clear();
      m_clip.setRequestId({});
      m_shelf.setRequestId({});  // 会话结束：清单清空，正在发的停掉（组网服务那边同时清空）
      m_offers.clear();
      m_reconnecting = false;
      emit changed();
    }
  }

  QVariantList AgentModel::offers() const {
    QVariantList out;
    for (const pb::FileOffer &f : m_offers) {
      out << QVariantMap {{"id", f.offerId()}, {"name", f.name()}, {"sizeText", sizeText(qint64(f.size()))}};
    }
    return out;
  }

  void AgentModel::bannerShown() {
    const QString key = m_requestId + QLatin1Char('/') + QString::number(m_showSeq);
    if (m_requestId.isEmpty() || m_reported.contains(key)) {
      return;
    }
    m_reported.insert(key);
    qInfo() << "meridiandesk: 提示条已显示，回报组网服务" << key;
    pb::BannerShownReport report;
    report.setRequestId(m_requestId);
    report.setShowSeq(m_showSeq);
    whenDone(ipc().ReportBannerShown(report), this, [](QGrpcCallReply *, const QGrpcStatus &) {});
  }

  void AgentModel::answer(bool allow, bool always) {
    if (m_asks.isEmpty()) {
      return;
    }
    pb::AnswerRequestMessage m;
    m.setRequestId(m_asks.first().requestId());
    m.setAllow(allow);
    m.setAlways(allow && always);
    // 不在本地先删：组网服务处理后推新的队列（同时回给控制端结果），以它为准
    whenDone(ipc().AnswerRequest(m), this, [](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = status.isOk() ? reply->read<pb::Result>() : std::nullopt;
      if (r && !r->code().isEmpty()) {
        qWarning() << "meridiandesk: 回答允许请求失败" << r->code();
      }
    });
  }

  void AgentModel::endSession() {
    whenDone(ipc().EndHostedSession(pb::Empty()), this, [](QGrpcCallReply *, const QGrpcStatus &) {});
  }

  void AgentModel::openSettings() {
    // 主窗口和后台模式是同一个程序，不带 --agent 启动就是主窗口。主窗口已经开着时新起的把“去本机设置”转给它、
    // 叫它到前面后退出（src/app/singlewindow.cpp）
    QProcess p;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("MERIDIANDESK_START_VIEW"), QStringLiteral("settings"));
    p.setProcessEnvironment(env);
    p.setProgram(QCoreApplication::applicationFilePath());
    if (!p.startDetached()) {
      qWarning() << "meridiandesk: 拉不起主窗口" << p.errorString();
    }
  }

}  // namespace meridiandesk::app
