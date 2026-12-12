// FileReceiver 的实现（filereceiver.h，R-031）。
#include "filereceiver.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

namespace meridiandesk::app {

  namespace {
    /// 「下载」里没被占用的路径：name 被占就试“名字 (1).扩展名”“名字 (2).扩展名”……（.part 也算占用：可能另一个同名的正在收）
    QString freePath(const QString &dir, const QString &name) {
      const QFileInfo info(name);
      const QString base = info.completeBaseName(), suffix = info.suffix();
      QString path = QDir(dir).filePath(name);
      for (int i = 1; QFile::exists(path) || QFile::exists(path + ".part"); ++i) {
        const QString alt = suffix.isEmpty() ? QStringLiteral("%1 (%2)").arg(base).arg(i)
                                             : QStringLiteral("%1 (%2).%3").arg(base).arg(i).arg(suffix);
        path = QDir(dir).filePath(alt);
      }
      return path;
    }

    /// 标成“来自网络”：Windows 的附件管理器据此在打开时提示。只有 NTFS 有这个流，写不进去就算了（FAT 的 U 盘）
    void markFromInternet([[maybe_unused]] const QString &path) {
#ifdef Q_OS_WIN
      QFile zone(path + ":Zone.Identifier");
      if (zone.open(QIODevice::WriteOnly)) {
        zone.write("[ZoneTransfer]\r\nZoneId=3\r\n");
      }
#endif
    }
  }  // namespace

  FileReceiver::FileReceiver(QObject *parent): QObject(parent) {}

  FileReceiver::~FileReceiver() {
    abortAll();
  }

  void FileReceiver::accept(const pb::FileChunk &c) {
    Incoming *in = m_open.value(c.transferId());
    if (!in) {
      if (c.offset() != 0) {
        return;  // 前面的块写失败扔掉过：后面的也不要
      }
      const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
      QDir().mkpath(dir);
      const QString name = QFileInfo(c.name()).fileName();  // 组网服务已只留文件名；这里再取一次，不信传来的
      in = new Incoming {std::make_unique<QFile>(), freePath(dir, name.isEmpty() ? tr("文件") : name), c.name()};
      in->file->setFileName(in->finalPath + ".part");
      m_open.insert(c.transferId(), in);
      if (!in->file->open(QIODevice::WriteOnly)) {
        emit failed(in->name, c.transferId());
        drop(c.transferId());
        return;
      }
    }
    if (in->file->write(c.data()) != c.data().size()) {
      emit failed(in->name, c.transferId());
      drop(c.transferId());
      return;
    }
    if (!c.last()) {
      return;
    }
    in->file->close();
    const QString path = in->finalPath, name = QFileInfo(path).fileName();
    if (!QFile::rename(in->file->fileName(), path)) {
      emit failed(in->name, c.transferId());
      drop(c.transferId());
      return;
    }
    markFromInternet(path);
    delete m_open.take(c.transferId());
    emit received(name, path, c.transferId());
  }

  void FileReceiver::abortAll() {
    const auto ids = m_open.keys();
    for (const QString &id : ids) {
      drop(id);
    }
  }

  void FileReceiver::drop(const QString &transferId) {
    Incoming *in = m_open.take(transferId);
    if (!in) {
      return;
    }
    in->file->close();
    in->file->remove();
    delete in;
  }

}  // namespace meridiandesk::app
