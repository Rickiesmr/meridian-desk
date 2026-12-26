// FileStore 的实现（filestore.h，R-047）。
#include "filestore.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>

#include <algorithm>

#ifdef Q_OS_MACOS
  #include <dirent.h>
#endif

namespace meridiandesk::app {

  namespace {
    constexpr int maxEntries = 5000;
    constexpr qsizetype maxListBytes = 3 << 20;  // 一条消息最多 4 MB：路径特别长时不到 5000 项就满了
    constexpr int maxParts = 256;  // 同时写着的文件数：控制端自己最多 6 个，多出来的是坏掉的，不让它占光句柄
    constexpr int staleDays = 1;
    constexpr qint64 maxChunk = 1 << 20;  // 同组网服务的 ChunkLimit
    constexpr int maxNameBytes = 200;  // 同组网服务的 fileNameMax：单段最多 255，留出“ (1)”和“.mdpart”
    const QString partSuffix = QStringLiteral(".mdpart");

    /// 可以用的绝对路径，"/" 分隔；不可用返回空
    QString usable(const QString &path) {
      if (path.contains(QChar(0))) {
        return {};
      }
      const QString p = QDir::cleanPath(QDir::fromNativeSeparators(path));
#ifdef Q_OS_WIN
      // 只认“盘符:/…”：挡住 \\服务器\共享、\\?\、\\.\ 设备；盘符后面再有冒号是 NTFS 的附加数据流
      static const QRegularExpression drive(QStringLiteral("^[A-Za-z]:/[^:]*$"));
      return drive.match(p).hasMatch() ? p : QString();
#else
      return p.startsWith(u'/') ? p : QString();
#endif
    }

    /// dir 里面的 rel 有没有哪一层已经是符号链接、联接：跟着写就落到别处去了。用户文件夹里自带一个叫
    /// “Application Data” 的联接，对方给一个同名文件夹就能写进开机启动
    bool throughLink(const QString &dir, const QString &rel) {
      QString at = dir;
      for (const QString &part : rel.split(u'/')) {
        at = QDir(at).filePath(part);
        if (const QFileInfo f(at); f.isSymLink() || f.isJunction()) {
          return true;
        }
      }
      return false;
    }

    pb::FileEntry entry(const QString &name, const QString &path, const QString &kind) {
      pb::FileEntry e;
      e.setName(name);
      e.setPath(path);
      e.setKind(kind);
      return e;
    }

    /// 打不开、建不了时说清原因：不在了、没权限、还是磁盘满
    QString whyNot(const QString &path, bool writing) {
      const QFileInfo info(path);
      if (!info.exists()) {
        return QStringLiteral("PATH_GONE");
      }
      if (writing && QStorageInfo(info.isDir() ? path : info.absolutePath()).bytesAvailable() < maxChunk) {
        return QStringLiteral("DISK_FULL");
      }
      return QStringLiteral("NO_ACCESS");
    }

    /// 没被占用的路径：被占就试“名字 (1).扩展名”……
    QString freePath(const QString &path) {
      if (!QFile::exists(path)) {
        return path;
      }
      const QFileInfo info(path);
      // “.gitignore”这种只有扩展名的，整个当名字
      const bool plain = info.suffix().isEmpty() || info.completeBaseName().isEmpty();
      const QString base = plain ? info.fileName() : info.completeBaseName(), ext = plain ? QString() : u'.' + info.suffix();
      for (int i = 1;; ++i) {
        const QString alt = info.dir().filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(i).arg(ext));
        if (!QFile::exists(alt)) {
          return alt;
        }
      }
    }

    /// 标成“来自网络”，Windows 打开时照例提醒（同 FileReceiver）；U 盘这类不支持的写不进去就算了
    void markFromInternet([[maybe_unused]] const QString &path) {
#ifdef Q_OS_WIN
      QFile zone(path + QStringLiteral(":Zone.Identifier"));
      if (zone.open(QIODevice::WriteOnly)) {
        zone.write("[ZoneTransfer]\r\nZoneId=3\r\n");
      }
#endif
    }

    /// 相对路径逐层清洗，拼回 "/" 分隔；有一层不能用就返回空
    QString safeRelative(const QString &name) {
      QStringList out;
      for (const QString &part : name.split(u'/')) {
        const QString s = FileStore::safeName(part);
        if (s.isEmpty()) {
          return {};
        }
        out << s;
      }
      return out.join(u'/');
    }
  }  // namespace

  FileStore::FileStore() = default;

  FileStore::~FileStore() {
    abortAll();
  }

  QString FileStore::safeName(const QString &name) {
    QString s = name;
    for (QChar &c : s) {
      if (c.unicode() < 0x20 || c.unicode() == 0x7f || QStringLiteral("/\\:*?\"<>|").contains(c)) {
        c = u'_';
      }
    }
    s = s.trimmed();
    if (s == u"." || s == u"..") {
      return {};
    }
    while (s.endsWith(u'.') || s.endsWith(u' ')) {
      s.chop(1);  // Windows 会悄悄去掉，“a.” 和 “a” 就成了同一个文件
    }
    static const QRegularExpression reserved(QStringLiteral("^(con|prn|aux|nul|com[0-9¹²³]|lpt[0-9¹²³]) *(\\.|$)"), QRegularExpression::CaseInsensitiveOption);
    if (reserved.match(s).hasMatch()) {
      s.prepend(u'_');
    }
    if (s.toUtf8().size() > maxNameBytes) {
      // 截名字、留扩展名：截没了扩展名就打不开了
      const qsizetype dot = s.lastIndexOf(u'.');
      const QString ext = dot > 0 && s.size() - dot <= 16 ? s.mid(dot) : QString();
      QString base = s.left(s.size() - ext.size());
      while (!base.isEmpty() && (base + ext).toUtf8().size() > maxNameBytes) {
        base.chop(base.back().isLowSurrogate() ? 2 : 1);
      }
      s = base + ext;
    }
    return s;
  }

  pb::FileReply FileStore::handle(const pb::FileCall &call) {
    pb::FileReply out;
    if (call.hasList()) {
      list(call.list().path(), out);
    } else if (call.hasMakeDir()) {
      makeDir(call.makeDir(), out);
    } else if (call.hasRead()) {
      read(call.read(), out);
    } else if (call.hasWriteBegin()) {
      writeBegin(call.writeBegin(), out);
    } else if (call.hasWrite()) {
      write(call.write(), out);
    } else if (call.hasWriteEnd()) {
      writeEnd(call.writeEnd(), out);
    } else if (call.hasAbort()) {
      abort(call.abort().transferId());
    } else if (call.hasSessionEnded()) {
      abortAll();
      m_done.clear();
    } else {
      out.setCode(QStringLiteral("VERSION_TOO_OLD"));  // 对方比这边新，要做的事这边不认识
    }
    out.setCallId(call.callId());
    return out;
  }

  void FileStore::places(pb::FileReply &out) const {
    QList<pb::FileEntry> all;
    const auto add = [&all](const char *name, QStandardPaths::StandardLocation where, const char *kind) {
      const QString p = QStandardPaths::writableLocation(where);
      if (!usable(p).isEmpty()) {  // 公司电脑把「文档」重定向到 \\服务器 时不列
        all << entry(QString::fromUtf8(name), usable(p), QString::fromLatin1(kind));
      }
    };
    add("桌面", QStandardPaths::DesktopLocation, "desktop");
    add("下载", QStandardPaths::DownloadLocation, "downloads");
    add("文档", QStandardPaths::DocumentsLocation, "documents");
    add("图片", QStandardPaths::PicturesLocation, "pictures");
    add("个人文件夹", QStandardPaths::HomeLocation, "home");
    for (const QStorageInfo &v : QStorageInfo::mountedVolumes()) {
      const QString root = v.rootPath();
      if (!v.isValid() || !v.isReady() || usable(root).isEmpty()) {
        continue;
      }
#ifdef Q_OS_WIN
      const QString letter = root.left(2);
      all << entry(v.name().isEmpty() ? QStringLiteral("本地磁盘 (%1)").arg(letter) : QStringLiteral("%1 (%2)").arg(v.name(), letter), root,
                   QStringLiteral("drive"));
#else
      // Mac 上除了启动盘和 /Volumes 下插着的，都是系统自己分的卷
      if (root == u"/" || root.startsWith(u"/Volumes/")) {
        all << entry(v.displayName(), root, QStringLiteral("drive"));
      }
#endif
    }
    out.setEntries(all);
  }

  void FileStore::list(const QString &path, pb::FileReply &out) const {
    if (path.isEmpty()) {
      places(out);
      return;
    }
    const QString p = usable(path);
    const QFileInfo dir(p);
    if (p.isEmpty() || !dir.isDir()) {
      out.setCode(QStringLiteral("PATH_GONE"));
      return;
    }
    if (!dir.isReadable()) {
      out.setCode(QStringLiteral("NO_ACCESS"));
      return;
    }
    QList<pb::FileEntry> all;
    qsizetype bytes = 0;
    QDirIterator it(p, QDir::AllEntries | QDir::NoDotAndDotDot);  // 不带 Hidden、System
    while (it.hasNext()) {
      const QFileInfo f = it.nextFileInfo();
      // 半截文件不列。快捷方式、符号链接、联接也不列：Qt 报的是它们指向的东西，跟着走会绕圈（C:/Users 里就有指回自己的联接），
      // 传过去也没有用
      if (f.fileName().endsWith(partSuffix) || f.isSymLink() || f.isJunction()) {
        continue;
      }
      bytes += f.fileName().toUtf8().size() + f.filePath().toUtf8().size() + 48;  // 48：种类、大小、时间和编号
      if (all.size() == maxEntries || bytes > maxListBytes) {
        out.setTruncated(true);
        break;
      }
      pb::FileEntry e = entry(f.fileName(), f.filePath(), f.isDir() ? QStringLiteral("dir") : QStringLiteral("file"));
      if (!f.isDir()) {
        e.setSize(quint64(f.size()));
      }
      e.setModifiedMs(f.lastModified().toMSecsSinceEpoch());
      all << e;
    }
#ifdef Q_OS_MACOS
    // 没授权看「桌面」「文稿」时 Mac 照样说“可读”，只是一项都列不出来；真去打开一次才知道是空的还是不让看
    if (all.isEmpty()) {
      DIR *d = opendir(QFile::encodeName(p).constData());
      if (d == nullptr) {
        out.setCode(QStringLiteral("NO_ACCESS"));
        return;
      }
      closedir(d);
    }
#endif
    out.setEntries(all);
    const QString up = QFileInfo(p).path();
    out.setParent(up == p ? QString() : up);
    out.setPath(p);
  }

  void FileStore::makeDir(const pb::FileMakeDir &q, pb::FileReply &out) const {
    const QString parent = usable(q.parent().isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : q.parent());
    const QString name = safeRelative(q.name());
    if (parent.isEmpty() || !QFileInfo(parent).isDir()) {
      out.setCode(QStringLiteral("PATH_GONE"));
    } else if (name.isEmpty()) {
      out.setCode(QStringLiteral("BAD_NAME"));
    } else if (throughLink(parent, name)) {
      out.setCode(QStringLiteral("NAME_TAKEN"));
    } else if (const QString path = QDir(parent).filePath(name); !QDir().mkpath(path)) {
      // 同名的文件挡着也走这里
      out.setCode(QFileInfo(path).isFile() ? QStringLiteral("NAME_TAKEN") : whyNot(parent, true));
    } else {
      out.setPath(path);
    }
  }

  void FileStore::read(const pb::FileRead &q, pb::FileReply &out) const {
    const QString p = usable(q.path());
    if (p.isEmpty() && QDir::fromNativeSeparators(q.path()).startsWith(u"//")) {
      out.setCode(QStringLiteral("NETWORK_PATH"));  // 从资源管理器粘贴来的，要说清为什么不行
      return;
    }
    if (p.isEmpty() || !QFileInfo(p).isFile()) {
      out.setCode(QStringLiteral("PATH_GONE"));
      return;
    }
    QFile f(p);  // 每段都重新打开：不占着文件，暂停几小时也不挡别的程序改它
    if (!f.open(QIODevice::ReadOnly)) {
      out.setCode(whyNot(p, false));
      return;
    }
    if (qint64(q.offset()) < f.size()) {
      const qint64 want = std::min({qint64(q.length()), maxChunk, f.size() - qint64(q.offset())});
      QByteArray data;
      if (f.seek(qint64(q.offset()))) {
        data = f.read(want);
      }
      if (data.size() != want) {
        out.setCode(QStringLiteral("NO_ACCESS"));  // 读错误：坏道，或被别的程序锁着这一段
        return;
      }
      out.setData(data);
    }
    // 大小和修改时间在读完之后才取：先取的话，正好在中间被改掉的最后一段发现不了
    out.setSize(quint64(f.size()));
    out.setModifiedMs(QFileInfo(p).lastModified().toMSecsSinceEpoch());
  }

  void FileStore::writeBegin(const pb::FileWriteBegin &q, pb::FileReply &out) {
    if (m_parts.contains(q.transferId()) || m_done.contains(q.transferId())) {
      return;  // 重发的
    }
    const QString dir = usable(q.dir().isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) : q.dir());
    const QString name = safeRelative(q.name());
    if (dir.isEmpty() || !QFileInfo(dir).isDir()) {
      out.setCode(QStringLiteral("PATH_GONE"));
      return;
    }
    if (name.isEmpty() || q.transferId().isEmpty()) {
      out.setCode(QStringLiteral("BAD_NAME"));
      return;
    }
    if (throughLink(dir, name)) {
      out.setCode(QStringLiteral("NAME_TAKEN"));
      return;
    }
    if (m_parts.size() >= maxParts) {
      out.setCode(QStringLiteral("UNAVAILABLE"));
      return;
    }
    const qint64 room = QStorageInfo(dir).bytesAvailable();
    if (room >= 0 && q.size() > quint64(room)) {
      out.setCode(QStringLiteral("DISK_FULL"));
      return;
    }
    auto part = std::make_shared<Part>();
    part->path = QDir(dir).filePath(name);
    part->size = qint64(q.size());
    const QString folder = QFileInfo(part->path).path();
    if (!QDir().mkpath(folder)) {
      out.setCode(whyNot(dir, true));
      return;
    }
    sweep(folder);
    // 半截文件名带上传输编号：同名的两个同时传也不会写到一起
    QString tag;
    for (const QChar c : q.transferId().left(36)) {
      tag += c.isLetterOrNumber() ? c : QChar(u'_');
    }
    part->file = std::make_unique<QFile>(QDir(folder).filePath(QStringLiteral("~%1%2").arg(tag, partSuffix)));
    if (!part->file->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
      out.setCode(whyNot(folder, true));
      return;
    }
    m_parts.insert(q.transferId(), part);
  }

  void FileStore::write(const pb::FileWrite &q, pb::FileReply &out) {
    const auto part = m_parts.value(q.transferId());
    const qint64 offset = qint64(q.offset());
    if (!part || offset < 0 || offset > part->size || q.data().size() > part->size - offset) {
      out.setCode(m_done.contains(q.transferId()) ? QString() : QStringLiteral("TRANSFER_LOST"));
      return;
    }
    if (!part->file->seek(offset) || part->file->write(q.data()) != q.data().size() || !part->file->flush()) {
      out.setCode(whyNot(part->file->fileName(), true));
    }
  }

  void FileStore::writeEnd(const pb::FileWriteEnd &q, pb::FileReply &out) {
    if (const auto it = m_done.constFind(q.transferId()); it != m_done.cend()) {
      out.setPath(*it);
      return;
    }
    const auto part = m_parts.value(q.transferId());
    if (!part || part->file->size() != part->size) {
      out.setCode(QStringLiteral("TRANSFER_LOST"));
      return;
    }
    part->file->close();
    const QString path = freePath(part->path);
    if (!part->file->rename(path)) {
      out.setCode(whyNot(part->file->fileName(), true));
      static_cast<void>(part->file->open(QIODevice::ReadWrite));  // 留着：用户点重试时再改一次名
      return;
    }
    markFromInternet(path);
    // 修改日期最后才设：往附加数据流里写也算改了文件，先设的会被冲掉（实测）
    if (q.modifiedMs() > 0 && part->file->open(QIODevice::ReadWrite)) {
      part->file->setFileTime(QDateTime::fromMSecsSinceEpoch(q.modifiedMs()), QFileDevice::FileModificationTime);
      part->file->close();
    }
    m_parts.remove(q.transferId());
    m_done.insert(q.transferId(), path);
    out.setPath(path);
  }

  void FileStore::sweep(const QString &folder) {
    if (m_swept.contains(folder)) {
      return;
    }
    m_swept.insert(folder);
    static const QRegularExpression ours(QStringLiteral("^~[0-9a-f-]{36}\\.mdpart$"));
    const QDateTime old = QDateTime::currentDateTime().addDays(-staleDays);  // 新的可能是另一个进程正在写的
    const auto files = QDir(folder).entryInfoList({u'*' + partSuffix}, QDir::Files | QDir::NoSymLinks);
    for (const QFileInfo &f : files) {
      if (ours.match(f.fileName()).hasMatch() && f.lastModified() < old) {
        QFile::remove(f.filePath());
      }
    }
  }

  void FileStore::abort(const QString &id) {
    if (const auto part = m_parts.take(id)) {
      part->file->remove();  // 自己先关再删
    }
  }

  void FileStore::abortAll() {
    const auto ids = m_parts.keys();
    for (const QString &id : ids) {
      abort(id);
    }
  }

}  // namespace meridiandesk::app
