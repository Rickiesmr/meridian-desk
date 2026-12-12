// FileSender 的实现（filesender.h，R-031）。
#include "filesender.h"

#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QUuid>

#include "../ipc/ipcclient.h"

namespace meridiandesk::app {

  namespace {
    constexpr qint64 chunkSize = 1 << 20;  // ipc.proto FileChunk.data ≤ 1 MB
    constexpr qint64 fileLimit = qint64(2) << 30;  // 组网服务的 FileLimit：超了不读文件，直接说
  }

  FileSender::FileSender(QObject *parent): QObject(parent) {}

  FileSender::~FileSender() = default;

  void FileSender::setRequestId(const QString &id) {
    if (id == m_requestId) {
      return;
    }
    m_requestId = id;
    if (id.isEmpty()) {  // 会话结束：没发完的、排着的都不发了，浮窗回到平时样子
      m_queue.clear();
      m_file.reset();
      m_transferId.clear();
      m_state = QStringLiteral("idle");
      m_message.clear();
    }
    emit changed();
  }

  void FileSender::send(const QVariantList &urls) {
    for (const QVariant &v : urls) {
      const QString path = v.toUrl().toLocalFile();
      if (path.isEmpty()) {
        continue;  // 浏览器里拖出来的链接之类，不是本机文件
      }
      if (QFileInfo(path).isDir()) {
        m_state = QStringLiteral("error");
        m_name = QFileInfo(path).fileName();
        m_message = tr("文件夹发不了，请先压缩成一个文件");
        emit changed();
        continue;
      }
      m_queue << path;
    }
    emit changed();
    next();
  }

  void FileSender::next() {
    if (m_file || m_queue.isEmpty() || m_requestId.isEmpty()) {
      return;
    }
    const QString path = m_queue.takeFirst();
    m_name = QFileInfo(path).fileName();
    m_message.clear();
    m_offset = 0;
    m_size = QFileInfo(path).size();
    if (m_size > fileLimit) {
      fail(QStringLiteral("FILE_TOO_LARGE"));
      return;
    }
    m_file = std::make_unique<QFile>(path);
    if (!m_file->open(QIODevice::ReadOnly)) {
      m_file.reset();
      m_state = QStringLiteral("error");
      m_message = tr("打不开这个文件（可能正被别的程序占用）");
      emit changed();
      next();
      return;
    }
    m_transferId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_state = QStringLiteral("sending");
    emit changed();
    sendChunk();
  }

  void FileSender::sendChunk() {
    const QByteArray data = m_file->read(chunkSize);
    if (data.isEmpty() && m_offset < m_size) {  // 发的过程中文件变短了（被别的程序改了）
      fail(QStringLiteral("TRANSFER_BROKEN"));
      return;
    }
    const bool last = m_offset + data.size() >= m_size;
    pb::FileChunk c;
    c.setRequestId(m_requestId);
    c.setTransferId(m_transferId);
    c.setName(m_name);
    c.setSize(quint64(m_size));
    c.setOffset(quint64(m_offset));
    c.setData(data);
    c.setLast(last);
    const qint64 n = data.size();
    whenDone(ipc().SendFileChunk(c), this, [this, n, last, tid = m_transferId](QGrpcCallReply *reply, const QGrpcStatus &status) {
      if (tid != m_transferId) {
        return;  // 会话结束、作废过的那次
      }
      auto r = reply->read<pb::Result>();
      const QString code = status.isOk() && r ? r->code() : QStringLiteral("UNAVAILABLE");
      if (!code.isEmpty()) {
        fail(code);
        return;
      }
      m_offset += n;
      if (!last) {
        emit changed();
        sendChunk();
        return;
      }
      m_file.reset();
      m_transferId.clear();
      m_state = QStringLiteral("sent");
      emit changed();
      next();
    });
  }

  void FileSender::fail(const QString &code) {
    m_file.reset();
    m_transferId.clear();
    m_state = QStringLiteral("error");
    m_message = codeText(code);
    if (code == QLatin1String("NOT_IN_SESSION")) {
      m_queue.clear();
    }
    emit changed();
    next();
  }

}  // namespace meridiandesk::app
