// FileShelf 的实现（fileshelf.h，R-035）。
#include "fileshelf.h"

#include <QClipboard>
#include <algorithm>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLocale>
#include <QMimeData>
#include <QUrl>
#include <QUuid>

namespace onedesk::app {

  namespace {
    constexpr qint64 chunkSize = 1 << 20;  // ipc.proto FileChunk.data ≤ 1 MB
    constexpr qint64 fileLimit = qint64(2) << 30;  // 组网服务的 FileLimit
    constexpr int offerLimit = 50;  // 组网服务的 OfferLimit
  }

  FileShelf::FileShelf(QObject *parent): QObject(parent) {}

  FileShelf::~FileShelf() {
    qDeleteAll(m_jobs);
  }

  QVariantList FileShelf::files() const {
    QVariantList out;
    for (const Offer &o : m_offers) {
      out << QVariantMap {{"id", o.id}, {"name", o.name}, {"sizeText", QLocale().formattedDataSize(o.size, 1, QLocale::DataSizeTraditionalFormat)}};
    }
    return out;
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
    if (!mime || !mime->hasUrls()) {
      return false;
    }
    QVariantList urls;
    for (const QUrl &u : mime->urls()) {
      if (u.isLocalFile()) {
        urls << u;
      }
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
    m_message.clear();
    m_serving.clear();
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
    auto *job = new Job {std::make_unique<QFile>(it->path), it->name, it->size, 0};
    if (!job->file->open(QIODevice::ReadOnly)) {
      delete job;
      m_message = tr("「%1」打不开了（可能被移走或正被别的程序占用）").arg(it->name);
      emit changed();
      return;
    }
    m_jobs.insert(w.transferId(), job);
    m_serving = it->name;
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
      if (!status.isOk() || !r || !r->code().isEmpty() || last) {
        finish(transferId);  // 失败的原因被控端的浮窗上有，这里不另说
        return;
      }
      job->offset += n;
      sendChunk(transferId);
    });
  }

  void FileShelf::finish(const QString &transferId) {
    delete m_jobs.take(transferId);
    if (m_jobs.isEmpty()) {
      m_serving.clear();
    }
    emit changed();
  }

}  // namespace onedesk::app
