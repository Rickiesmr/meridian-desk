// FileShelf 的实现（fileshelf.h，R-035）。
#include "fileshelf.h"

#include <QClipboard>
#include <QDateTime>
#include <algorithm>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMimeData>
#include <QUrl>
#include <QUuid>

namespace meridiandesk::app {

  namespace {
    constexpr qint64 chunkSize = 1 << 20;  // ipc.proto FileChunk.data ≤ 1 MB
    constexpr qint64 fileLimit = qint64(2) << 30;  // 组网服务的 FileLimit
    constexpr int offerLimit = 50;  // 组网服务的 OfferLimit
  }

  FileShelf::FileShelf(QObject *parent): QObject(parent) {
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &FileShelf::onClipboard);
  }

  void FileShelf::onClipboard() {
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (mime && mime->hasUrls()) {
      const QList<QUrl> urls = mime->urls();
      if (std::any_of(urls.cbegin(), urls.cend(), [](const QUrl &u) { return u.isLocalFile(); })) {
        m_localCopyAt = QDateTime::currentMSecsSinceEpoch();
      }
    }
  }

  FileShelf::~FileShelf() {
    qDeleteAll(m_jobs);
  }

  QVariantList FileShelf::files() const {
    QVariantList out;
    for (const Offer &o : m_offers) {
      // 同一个文件对方可能同时开了几次下载：取进度最大的那次
      qreal progress = -1;
      for (const Job *j : m_jobs) {
        if (j->offerId == o.id) {
          progress = qMax(progress, o.size > 0 ? qreal(j->offset) / qreal(o.size) : 0.0);
        }
      }
      const QString state = progress >= 0 ? QStringLiteral("downloading") : o.done ? QStringLiteral("done") : QStringLiteral("waiting");
      out << QVariantMap {{"id", o.id}, {"name", o.name}, {"sizeText", sizeText(o.size)}, {"state", state}, {"progress", qMax(progress, 0.0)}};
    }
    return out;
  }

  QVariantList FileShelf::received() const {
    QVariantList out;
    for (const QString &path : m_received) {
      const QFileInfo info(path);
      out << QVariantMap {{"name", info.fileName()}, {"sizeText", sizeText(info.size())},
                          {"folderUrl", QUrl::fromLocalFile(info.absolutePath()).toString()}};
    }
    return out;
  }

  void FileShelf::noteReceived(const QString &path, const QString &transferId) {
    if (m_requestId.isEmpty()) {
      return;
    }
    for (PeerFile &p : m_peer) {
      if (!transferId.isEmpty() && p.transferId == transferId) {
        p.transferId.clear();
        p.path = path;  // 自己点了下载的：在那一行上显示“已存进「下载」”，不再列进 received
        emit changed();
        return;
      }
    }
    m_received.prepend(path);  // 名字用存下的文件名：重名时加了“ (1)”，和「下载」里看到的一致
    emit changed();
  }

  QVariantList FileShelf::peerFiles() const {
    QVariantList out;
    for (const PeerFile &p : m_peer) {
      if (!p.shown) {
        continue;
      }
      const QString state = !p.transferId.isEmpty() ? QStringLiteral("downloading") : !p.path.isEmpty() ? QStringLiteral("saved") : QStringLiteral("ready");
      const qreal progress = p.size > 0 ? qreal(p.got) / qreal(p.size) : 0.0;
      const QString folder = p.path.isEmpty() ? QString() : QUrl::fromLocalFile(QFileInfo(p.path).absolutePath()).toString();
      out << QVariantMap {{"id", p.id}, {"name", p.name}, {"sizeText", sizeText(p.size)}, {"state", state}, {"progress", progress},
                          {"folderUrl", folder}};
    }
    return out;
  }

  void FileShelf::setPeerOffers(const pb::FileOffers &list) {
    if (list.requestId() != m_requestId) {
      return;
    }
    QList<PeerFile> next;
    for (const pb::FileOffer &f : list.offers()) {
      // 还在清单里的保留下载状态和列没列出来（对方又复制了别的文件，整份清单重发）
      auto it = std::find_if(m_peer.cbegin(), m_peer.cend(), [&](const PeerFile &p) { return p.id == f.offerId(); });
      if (it != m_peer.cend()) {
        next << *it;
      } else {
        next << PeerFile {f.offerId(), f.name(), qint64(f.size())};
        m_peerCopyAt = QDateTime::currentMSecsSinceEpoch();
      }
    }
    m_peer = next;
    emit changed();
  }

  void FileShelf::noteChunk(const pb::FileChunk &c) {
    for (PeerFile &p : m_peer) {
      if (p.transferId == c.transferId()) {
        p.got = qint64(c.offset()) + c.data().size();
        emit changed();
        return;
      }
    }
  }

  void FileShelf::noteFailed(const QString &transferId) {
    for (PeerFile &p : m_peer) {
      if (!transferId.isEmpty() && p.transferId == transferId) {
        p.transferId.clear();
        p.got = 0;
        emit changed();
      }
    }
  }

  void FileShelf::fetch(const QString &id) {
    auto it = std::find_if(m_peer.begin(), m_peer.end(), [&](const PeerFile &p) { return p.id == id; });
    if (m_requestId.isEmpty() || it == m_peer.end() || !it->transferId.isEmpty()) {
      return;
    }
    const QString transferId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    it->transferId = transferId;
    it->got = 0;
    m_message.clear();
    emit changed();
    pb::FileRequest req;
    req.setRequestId(m_requestId);
    req.setOfferId(id);
    req.setTransferId(transferId);
    whenDone(ipc().FetchFile(req), this, [this, transferId](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = reply->read<pb::Result>();
      const QString code = status.isOk() && r ? r->code() : QStringLiteral("UNAVAILABLE");
      if (code.isEmpty()) {
        return;  // 对方开始发了：块经 Connect 流来，noteChunk、noteReceived 跟进
      }
      noteFailed(transferId);
      m_message = code == QLatin1String("VERSION_TOO_OLD") ? tr("对方要升级才能从它那里拿文件") : codeText(code);
      emit changed();
    });
  }

  void FileShelf::add(const QVariantList &urls) {
    if (m_requestId.isEmpty()) {
      return;
    }
    m_message.clear();
    bool added = false;
    for (const QVariant &v : urls) {
      const QString path = v.toUrl().toLocalFile();
      const QFileInfo info(path);
      if (path.isEmpty() || !info.exists()) {
        continue;  // 浏览器里拖出来的链接之类，不是本机文件
      }
      if (info.isDir()) {
        m_message = tr("文件夹发不了，请先压缩成一个文件");
        continue;
      }
      if (info.size() > fileLimit) {
        m_message = codeText(QStringLiteral("FILE_TOO_LARGE"));
        continue;
      }
      if (m_offers.size() >= offerLimit) {
        m_message = codeText(QStringLiteral("TOO_MANY_FILES"));
        break;
      }
      const QString abs = info.absoluteFilePath();
      if (std::any_of(m_offers.cbegin(), m_offers.cend(), [&](const Offer &o) { return o.path == abs; })) {
        continue;  // 同一个文件放两次：列表里只留一个
      }
      m_offers << Offer {QUuid::createUuid().toString(QUuid::WithoutBraces), abs, info.fileName(), info.size()};
      added = true;
    }
    emit changed();
    if (added) {
      sync();
    }
  }

  bool FileShelf::paste() {
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    QVariantList urls;
    if (mime && mime->hasUrls()) {
      for (const QUrl &u : mime->urls()) {
        if (u.isLocalFile()) {
          urls << u;
        }
      }
    }
    const bool hidden = std::any_of(m_peer.cbegin(), m_peer.cend(), [](const PeerFile &p) { return !p.shown; });
    // 两端在同一台电脑上（开发时）对方复制文件也会改本机剪贴板，但清单总是在复制之后才到，仍按对方的算
    if (hidden && (urls.isEmpty() || m_peerCopyAt >= m_localCopyAt)) {
      for (PeerFile &p : m_peer) {
        p.shown = true;
      }
      m_message.clear();
      emit changed();
      return true;
    }
    if (urls.isEmpty()) {
      return false;
    }
    add(urls);
    return true;
  }

  void FileShelf::remove(const QString &id) {
    m_offers.removeIf([&](const Offer &o) { return o.id == id; });
    m_message.clear();
    emit changed();
    sync();
  }

  void FileShelf::setRequestId(const QString &id) {
    if (id == m_requestId) {
      return;
    }
    m_requestId = id;
    m_offers.clear();
    qDeleteAll(m_jobs);
    m_jobs.clear();
    m_received.clear();
    m_peer.clear();
    m_message.clear();
    emit changed();
  }

  void FileShelf::sync() {
    if (m_requestId.isEmpty()) {
      return;
    }
    pb::FileOffers req;
    req.setRequestId(m_requestId);
    QList<pb::FileOffer> list;
    for (const Offer &o : m_offers) {
      pb::FileOffer f;
      f.setOfferId(o.id);
      f.setName(o.name);
      f.setSize(quint64(o.size));
      list << f;
    }
    req.setOffers(list);
    whenDone(ipc().OfferFiles(req), this, [this, rid = m_requestId](QGrpcCallReply *reply, const QGrpcStatus &status) {
      if (rid != m_requestId) {
        return;  // 会话已经换了
      }
      auto r = reply->read<pb::Result>();
      const QString code = status.isOk() && r ? r->code() : QStringLiteral("UNAVAILABLE");
      if (code == QLatin1String("VERSION_TOO_OLD")) {
        m_message = tr("对方要升级才能下载");
      } else if (!code.isEmpty()) {
        m_message = codeText(code);
      } else {
        return;
      }
      emit changed();
    });
  }

  void FileShelf::serve(const pb::FileRequest &w) {
    if (w.requestId() != m_requestId || m_jobs.contains(w.transferId())) {
      return;
    }
    auto it = std::find_if(m_offers.cbegin(), m_offers.cend(), [&](const Offer &o) { return o.id == w.offerId(); });
    if (it == m_offers.cend()) {
      return;  // 刚移除：被控端等不到块，一分钟后自己说传输断了
    }
    auto *job = new Job {std::make_unique<QFile>(it->path), it->id, it->name, it->size, 0};
    if (!job->file->open(QIODevice::ReadOnly)) {
      delete job;
      m_message = tr("「%1」打不开了（可能被移走或正被别的程序占用）").arg(it->name);
      emit changed();
      return;
    }
    m_jobs.insert(w.transferId(), job);
    emit changed();
    sendChunk(w.transferId());
  }

  void FileShelf::sendChunk(const QString &transferId) {
    Job *job = m_jobs.value(transferId);
    if (!job) {
      return;
    }
    // 按放上去时的大小发：被控端组网服务按清单里的大小核对，文件之后变长了也只发那么多
    const QByteArray data = job->file->read(qMin(chunkSize, job->size - job->offset));
    if (data.size() < qMin(chunkSize, job->size - job->offset)) {
      finish(transferId);  // 文件变短了（被别的程序改了）：被控端等不到下一块，按传输断了处理
      return;
    }
    const bool last = job->offset + data.size() >= job->size;
    pb::FileChunk c;
    c.setRequestId(m_requestId);
    c.setTransferId(transferId);
    c.setName(job->name);
    c.setSize(quint64(job->size));
    c.setOffset(quint64(job->offset));
    c.setData(data);
    c.setLast(last);
    const qint64 n = data.size();
    whenDone(ipc().SendFileChunk(c), this, [this, transferId, n, last](QGrpcCallReply *reply, const QGrpcStatus &status) {
      Job *job = m_jobs.value(transferId);
      if (!job) {
        return;  // 会话结束、作废过的那次
      }
      auto r = reply->read<pb::Result>();
      const bool ok = status.isOk() && r && r->code().isEmpty();
      if (ok && last) {
        for (Offer &o : m_offers) {
          if (o.id == job->offerId) {
            o.done = true;  // 最后一块被控端组网服务收下了才算（它写完、改好名才回）
          }
        }
      }
      if (!ok || last) {
        finish(transferId);  // 失败的原因被控端的浮窗上有，这里只退回“等对方下载”
        return;
      }
      job->offset += n;
      emit changed();  // 进度
      sendChunk(transferId);
    });
  }

  void FileShelf::finish(const QString &transferId) {
    delete m_jobs.take(transferId);
    emit changed();
  }

}  // namespace meridiandesk::app
