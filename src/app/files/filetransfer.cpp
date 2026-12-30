// FileTransfer 的实现（filetransfer.h，R-047）。
#include "filetransfer.h"

#include <QClipboard>
#include <QDir>
#include <QGuiApplication>
#include <QMimeData>

#include "../session/clipboardowner.h"

namespace meridiandesk::app {

  FileTransfer::FileTransfer(QObject *parent):
      QObject(parent) {
    connect(&m_queue, &TransferQueue::landed, this, [this](bool toRemote, const QString &dir) {
      FilePane &pane = toRemote ? m_remotePane : m_localPane;
      if (pane.path() == dir && !dir.isEmpty()) {
        pane.landed();
      }
    });
  }

  void FileTransfer::setRequestId(const QString &id) {
    m_remote.setRequestId(id);
    if (id.isEmpty()) {
      m_queue.drop();
      pb::FileCall over;
      over.setSessionEnded(true);
      m_local.call(over, [](const pb::FileReply &) {});  // 本机这一半也忘掉这次会话传过什么
      m_localPane.reset();
      m_remotePane.reset();
      m_opened = false;
    }
  }

  void FileTransfer::opened() {
    if (!m_opened) {
      m_opened = true;
      m_localPane.open({});
      m_remotePane.open({});
    }
  }

  void FileTransfer::send() { move(true); }

  void FileTransfer::fetch() { move(false); }

  void FileTransfer::move(bool toRemote) {
    FilePane &src = toRemote ? m_localPane : m_remotePane, &dst = toRemote ? m_remotePane : m_localPane;
    QList<TransferQueue::Source> all;
    for (const pb::FileEntry &e : src.selection()) {
      all << TransferQueue::Source {e.path(), e.name(), e.kind() == u"dir", qint64(e.size())};
    }
    src.selectAll(false);  // 免得以为没点上又点一次，传两份
    m_queue.add(toRemote, all, dst.path());
  }

  void FileTransfer::sendUrls(const QList<QUrl> &urls) {
    QStringList paths;
    for (const QUrl &u : urls) {
      if (u.isLocalFile()) {
        paths << QDir::cleanPath(u.toLocalFile());  // 文件夹的网址结尾带 "/"
      }
    }
    // 目标按松手那一刻算；看的时候会话结束了就作废
    m_local.look(paths, [this, dir = m_remotePane.path(), session = m_remote.requestId()](const QList<pb::FileEntry> &found) {
      if (session.isEmpty() || session != m_remote.requestId()) {
        return;
      }
      QList<TransferQueue::Source> all;
      for (const pb::FileEntry &e : found) {
        all << TransferQueue::Source {e.path(), e.name(), e.kind() == u"dir", qint64(e.size())};
      }
      m_queue.add(true, all, dir);
    });
  }

  bool FileTransfer::paste() {
    if (clipboardFromRemoteTool()) {
      return false;  // 别的远程软件放的不是本机文件，读它还会卡住界面
    }
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime || !mime->hasUrls()) {
      return false;
    }
    sendUrls(mime->urls());
    return true;
  }

}  // namespace meridiandesk::app
