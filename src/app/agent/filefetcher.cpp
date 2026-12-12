// FileFetcher 的实现（filefetcher.h，R-035）。
#include "filefetcher.h"

#include <QDebug>
#include <QFileInfo>
#include <QUrl>
#include <QUuid>
#include <utility>

namespace meridiandesk::app {

  FileFetcher::FileFetcher(QObject *parent): QObject(parent) {
    connect(&m_receiver, &FileReceiver::received, this, [this](const QString &, const QString &path) { m_savedPath = path; });
  }

  FileFetcher::~FileFetcher() {
    // 先整份拿出来再取消：取消可能当场发 finished，回调里会改 m_fetches
    const QHash<QString, Fetch> fetches = std::exchange(m_fetches, {});
    for (const Fetch &f : fetches) {
      f.stream->cancel();
      f.stream->deleteLater();
    }
  }

  void FileFetcher::setRequestId(const QString &id) {
    if (id == m_requestId) {
      return;
    }
    m_requestId = id;
    const QHash<QString, Fetch> fetches = std::exchange(m_fetches, {});  // 同析构：取消可能当场发 finished
    for (const Fetch &f : fetches) {
      f.stream->cancel();  // finished 回调按传输编号找不到它，就只是放掉
      f.stream->deleteLater();
    }
    m_receiver.abortAll();  // 没下完的不留半截
    m_states.clear();
    emit changed();
  }

  void FileFetcher::download(const QString &id) {
    if (m_requestId.isEmpty() || m_states.value(id).toMap().value("state") == QLatin1String("downloading")) {
      return;
    }
    const QString tid = QUuid::createUuid().toString(QUuid::WithoutBraces);
    pb::FileRequest req;
    req.setRequestId(m_requestId);
    req.setOfferId(id);
    req.setTransferId(tid);
    QGrpcServerStream *stream = ipc().DownloadFile(req).release();
    m_fetches.insert(tid, Fetch {id, stream, false});
    setState(id, {{"state", "downloading"}, {"progress", 0.0}});
    connect(stream, &QGrpcServerStream::messageReceived, this, [this, tid, stream] {
      if (auto e = stream->read<pb::DownloadEvent>()) {
        onEvent(tid, *e);
      }
    });
    connect(stream, &QGrpcServerStream::finished, this, [this, tid, stream] {
      stream->deleteLater();
      auto it = m_fetches.find(tid);
      if (it == m_fetches.end()) {
        return;  // 会话结束时已经放掉了
      }
      const Fetch f = *it;
      m_fetches.erase(it);
      if (!f.ended) {  // 流没带结果就断了：组网服务不在了
        m_receiver.abort(tid);
        setState(f.offerId, {{"state", "error"}, {"message", codeText(QStringLiteral("UNAVAILABLE"))}});
      }
    });
  }

  void FileFetcher::onEvent(const QString &transferId, const pb::DownloadEvent &e) {
    auto it = m_fetches.find(transferId);
    if (it == m_fetches.end()) {
      return;
    }
    const QString offerId = it->offerId;
    if (e.hasChunk()) {
      const pb::FileChunk &c = e.chunk();
      m_savedPath.clear();
      m_receiver.accept(c);
      if (c.last()) {
        it->savedPath = m_savedPath;
      }
      const double progress = c.size() > 0 ? double(c.offset() + quint64(c.data().size())) / double(c.size()) : 1.0;
      setState(offerId, {{"state", "downloading"}, {"progress", progress}});
      return;
    }
    if (!e.hasEnded()) {
      return;
    }
    it->ended = true;
    const QString code = e.ended().code();
    if (!code.isEmpty()) {
      m_receiver.abort(transferId);
      qInfo() << "meridiandesk: 下载控制端放上来的文件没成" << code;
      setState(offerId, {{"state", "error"}, {"message", codeText(code)}});
    } else if (it->savedPath.isEmpty()) {
      setState(offerId, {{"state", "error"}, {"message", tr("没能存进「下载」：看看磁盘空间")}});
    } else {
      setState(offerId, {{"state", "saved"}, {"progress", 1.0},
                         {"folderUrl", QUrl::fromLocalFile(QFileInfo(it->savedPath).absolutePath()).toString()}});
    }
  }

  void FileFetcher::setState(const QString &offerId, const QVariantMap &state) {
    m_states.insert(offerId, state);
    emit changed();
  }

}  // namespace meridiandesk::app
