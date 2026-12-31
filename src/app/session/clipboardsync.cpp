// 剪贴板同步的实现（clipboardsync.h）。
#include "clipboardsync.h"

#include <QBuffer>
#include <QClipboard>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImageReader>
#include <QMimeData>
#include <QPointer>
#include <QThreadPool>
#include <QUrl>
#include <algorithm>
#include <utility>

#include "../ipc/ipcclient.h"
#include "clipboardowner.h"

namespace meridiandesk::app {

  namespace {
    constexpr int pollMs = 500;  // 多久看一次计数：R-007 要 2 秒内到对方
    constexpr int echoMs = 2000;  // 刚对上的内容多久以内不再推
    constexpr int lateMs = 2000;  // 暂停以后多久以内推来的还收
    constexpr int retryMs = 300;  // 剪贴板被占着时隔多久再试
    constexpr int maxWrites = 10;
    constexpr int maxReads = 5;
    constexpr qint64 maxImageFile = 64 * 1024 * 1024;  // 更大的图片文件不解：解开要占几百 MB 内存，走文件传输

    /// 图片的摘要：去掉透明通道再算（系统剪贴板的位图常丢透明通道），两端判断“是不是刚同步过的那张”
    QByteArray imageKey(const QImage &image) {
      const QImage rgb = image.convertToFormat(QImage::Format_RGB32);
      return QCryptographicHash::hash(QByteArrayView(rgb.constBits(), rgb.sizeInBytes()), QCryptographicHash::Sha1);
    }

    /// 压到 1.5 MB 以内（组网服务 ClipboardImageLimit）：先 PNG（截图多半放得下、不失真），放不下改 JPEG，再放不下逐次缩小
    QByteArray encodeImage(QImage image) {
      const qsizetype limit = 1536 * 1024;
      QByteArray out;
      QBuffer buf(&out);
      buf.open(QIODevice::WriteOnly);
      image.save(&buf, "PNG");
      for (int i = 0; out.size() > limit && i < 8; ++i) {
        if (i > 0) {
          image = image.scaled(image.size() * 0.8, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        out.clear();
        buf.seek(0);
        image.convertToFormat(QImage::Format_RGB32).save(&buf, "JPG", 88);
      }
      return out.size() > limit ? QByteArray() : out;
    }

    /// 是一个图片文件就返回路径，否则空
    QString imageFile(const QList<QUrl> &urls) {
      if (urls.size() != 1) {
        return {};
      }
      const QFileInfo info(urls.first().toLocalFile());
      const bool known = QImageReader::supportedImageFormats().contains(info.suffix().toLower().toLatin1());
      return known && info.isFile() && info.size() <= maxImageFile ? info.filePath() : QString();
    }

    /// 在后台线程跑 work，做完回主线程调 done。4K 图片的编码、解码要几百毫秒，串流时主线程还要画画面，不能占
    template<class Work, class Done>
    void inBackground(QObject *ctx, Work work, Done done) {
      QThreadPool::globalInstance()->start([guard = QPointer<QObject>(ctx), work, done] {
        auto result = work();
        QMetaObject::invokeMethod(QCoreApplication::instance(), [guard, result, done] {
          if (guard) {
            done(result);
          }
        });
      });
    }

    /// 压好的图片和它的摘要；data 为空是读不出来或压不下去
    struct Encoded {
      QByteArray key;
      QByteArray data;
    };
  }  // namespace

  ClipboardSync::ClipboardSync(QObject *parent):
      QObject(parent) {
    // 只看系统剪贴板（QClipboard::Clipboard）：Linux 的选中区（Selection）不算“复制”
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &ClipboardSync::onChanged);
    m_poll.setInterval(pollMs);
    connect(&m_poll, &QTimer::timeout, this, [this] {
      const int now = m_counter();
      if (now != m_count) {
        m_count = now;
        onChanged();
      }
    });
#ifdef Q_OS_MACOS
    m_counter = pasteboardChangeCount;
#endif
  }

  void ClipboardSync::setChangeCounter(std::function<int()> counter) {
    m_counter = std::move(counter);
  }

  void ClipboardSync::setRequestId(const QString &requestId) {
    if (requestId == m_requestId) {
      return;  // 提示条补发（重连）时编号没变：不重来，免得漏掉这中间复制的
    }
    m_requestId = requestId;
    ++m_writeJob;
    ++m_pushJob;
    m_pendingText.clear();
    m_pendingImage = {};
    synced({}, {});
    if (requestId.isEmpty() || !m_counter) {
      m_poll.stop();
    } else {
      m_count = m_counter();  // 会话开始前复制的不推（控制端另外调 pushCurrent）
      m_poll.start();
    }
  }

  void ClipboardSync::synced(const QString &text, const QByteArray &image) {
    m_lastText = text;
    m_lastImage = image;
    m_syncedAt.start();
  }

  bool ClipboardSync::echo(const QString &text, const QByteArray &image) const {
    return m_syncedAt.isValid() && m_syncedAt.elapsed() < echoMs && text == m_lastText && image == m_lastImage;
  }

  bool ClipboardSync::holds(const QString &text, const QByteArray &image) const {
    if (text != m_lastText || image != m_lastImage) {
      return false;  // 先比记下的，不一样就不用去读剪贴板（大图要几十毫秒）
    }
    if (clipboardFromRemoteTool()) {
      return false;  // 不能读，按不一样算，照写
    }
    const QClipboard *clipboard = QGuiApplication::clipboard();
    const QMimeData *mime = clipboard->mimeData();
    if (!mime || mime->hasUrls()) {
      return false;  // 中间复制过文件：文件不同步，记下的没变，剪贴板其实换过了
    }
    return image.isEmpty() ? !mime->hasImage() && clipboard->text() == text
                           : mime->hasImage() && !mime->hasText() && imageKey(clipboard->image()) == image;
  }

  bool ClipboardSync::ignoring() const { return m_paused && m_pausedAt.elapsed() > lateMs; }

  void ClipboardSync::setPaused(bool paused) {
    if (paused == m_paused) {
      return;
    }
    m_paused = paused;
    if (paused) {
      m_changedWhilePaused = false;
      m_pausedAt.start();
    } else if (m_changedWhilePaused) {
      onChanged();
    }
  }

  void ClipboardSync::write(const QString &text) {
    if (ignoring()) {
      return;
    }
    ++m_writeJob;
    ++m_pushJob;
    if (holds(text, {})) {
      m_pendingText.clear();
      m_pendingImage = {};
      m_syncedAt.start();
      return;
    }
    m_pendingText = text;
    m_pendingImage = {};
    m_writes = 0;
    tryWrite();
  }

  void ClipboardSync::writeImage(const QByteArray &data) {
    if (ignoring()) {
      return;
    }
    const quint64 job = ++m_writeJob;
    ++m_pushJob;
    inBackground(this, [data] {
      const QImage image = QImage::fromData(data);
      return std::pair(image, image.isNull() ? QByteArray() : imageKey(image));
    }, [this, job, bytes = data.size()](const std::pair<QImage, QByteArray> &decoded) {
      const auto &[image, key] = decoded;
      if (job != m_writeJob) {
        return;  // 解码期间又来了新的，或本机又复制了
      }
      if (image.isNull()) {
        qInfo() << "meridiandesk: 对方复制的图片解不开，字节数" << bytes;
        return;
      }
      m_pendingText.clear();
      if (holds({}, key)) {
        m_pendingImage = {};
        m_syncedAt.start();
        return;
      }
      m_pendingImage = image;
      m_writes = 0;
      tryWrite();
    });
  }

  void ClipboardSync::tryWrite() {
    // 剪贴板同一时刻只能被一个程序打开：别的程序（剪贴板历史、远程工具）正占着时，Qt 重试几下就放弃、也不报错，
    // 对方复制的内容就丢了（2026-12-11 实测本机剪贴板被占了几秒，Qt 日志“Unable to obtain clipboard”）。
    // 写完读回来核对，不对就隔 300 毫秒再写，最多 10 次（3 秒）；期间又来了新的就只写新的
    QClipboard *clipboard = QGuiApplication::clipboard();
    const bool picture = !m_pendingImage.isNull();
    synced(m_pendingText, picture ? imageKey(m_pendingImage) : QByteArray());
    if (picture) {
      clipboard->setImage(m_pendingImage);
    } else {
      clipboard->setText(m_pendingText);
    }
    m_syncedAt.start();
    if (m_counter) {
      m_count = m_counter();  // 自己写的不算变化
    }
    // 刚写完就被别的远程软件接手了：不能读回来核对，也不跟它抢
    const bool taken = clipboardFromRemoteTool();
    const QMimeData *mime = taken ? nullptr : clipboard->mimeData();
    const bool ok = taken || (picture ? mime && mime->hasImage() && !mime->hasText() : clipboard->text() == m_pendingText);
    if (!ok && ++m_writes < maxWrites) {
      QTimer::singleShot(retryMs, this, [this, job = m_writeJob] {
        if (job == m_writeJob) {
          tryWrite();
        }
      });
      return;
    }
    if (ok) {  // 只记字数和尺寸
      qInfo() << "meridiandesk: 写入对方复制的内容，字数" << m_pendingText.size() << "图片" << m_pendingImage.size() << "试了" << m_writes + 1 << "次";
    } else {
      qWarning() << "meridiandesk: 对方复制的内容没写进去（被别的程序占着），字数" << m_pendingText.size() << "图片" << m_pendingImage.size();
    }
    m_pendingText.clear();
    m_pendingImage = {};
  }

  void ClipboardSync::pushCurrent() {
    onChanged();
  }

  void ClipboardSync::readLater() {
    if (++m_reads > maxReads) {
      m_reads = 0;
      return;  // 真的是空的（被清空了）
    }
    QTimer::singleShot(retryMs, this, [this, job = m_pushJob] {
      if (job == m_pushJob) {
        onChanged();
      }
    });
  }

  void ClipboardSync::onChanged() {
    if (m_requestId.isEmpty()) {
      return;
    }
    if (m_paused) {
      m_changedWhilePaused = true;
      return;
    }
    if (clipboardFromRemoteTool()) {
      // 它已经在替两台电脑同步了，我们再推一遍只会来回传；读它的内容还会卡住主线程
      qInfo() << "meridiandesk: 复制的内容是别的远程软件放的，不读也不推";
      return;
    }
    const QClipboard *clipboard = QGuiApplication::clipboard();
    const QMimeData *mime = clipboard->mimeData();
    if (!mime || mime->formats().isEmpty()) {
      readLater();
      return;
    }
    m_reads = 0;
    const QString text = clipboard->text();
    const QImage image = mime->hasImage() ? clipboard->image() : QImage();
    // 复制的是文件：系统也给一份路径文本，同步过去只会用本机路径盖掉对方的剪贴板，对方用不上，文件走文件传输。
    // 例外是单独一个图片文件（资源管理器里的图片、微信聊天里的图片）：用户要的是在对方粘贴出这张图
    const QList<QUrl> urls = mime->hasUrls() ? mime->urls() : QList<QUrl>();  // 存一份：urls() 每次返回新列表
    if (!urls.isEmpty() && std::all_of(urls.cbegin(), urls.cend(), [](const QUrl &u) { return u.isLocalFile(); })) {
      const QString file = imageFile(urls);
      if (!file.isEmpty()) {
        pushImage(image, file);
      }
      return;
    }
    // 有文字的（表格、网页）只同步文字；截图、复制的图片没有文字，有的程序会附一段空白
    if (!image.isNull() && text.trimmed().isEmpty()) {
      pushImage(image, {});
      return;
    }
    if (text.isEmpty() || echo(text, {})) {
      return;
    }
    ++m_pushJob;
    ++m_writeJob;
    synced(text, {});
    pb::ClipboardText msg;
    msg.setRequestId(m_requestId);
    msg.setText(text);
    msg.setSeq(++m_seq);
    whenDone(ipc().PushClipboard(msg), this, [this](QGrpcCallReply *reply, const QGrpcStatus &status) {
      auto r = reply->read<pb::Result>();
      if (status.isOk() && r && r->code() == QLatin1String("TOO_LARGE")) {
        emit truncated();
      } else if (!status.isOk() || !r || !r->code().isEmpty()) {
        // 记下哪一段没过去（结果码），内容不记；用户报同步不了时按它查
        qInfo() << "meridiandesk: 复制的文字没同步过去" << (r ? r->code() : status.message());
      }
      // 其他失败（会话刚结束、对方不在）不打扰用户：剪贴板同步是顺带的，失败只是这一次没同步
    });
  }

  void ClipboardSync::pushImage(const QImage &image, const QString &file) {
    const quint64 job = ++m_pushJob;
    const bool fresh = m_syncedAt.isValid() && m_syncedAt.elapsed() < echoMs;  // 按复制那一刻算，不算压缩花的时间
    const QByteArray skip = fresh ? m_lastImage : QByteArray();
    inBackground(this, [image, file, skip] {
      QImage picture = image;
      if (picture.isNull() && !file.isEmpty()) {
        QImageReader reader(file);
        reader.setAutoTransform(true);  // 手机照片按 EXIF 方向转正
        picture = reader.read();
      }
      if (picture.isNull()) {
        return Encoded();
      }
      const QByteArray key = imageKey(picture);
      return key == skip ? Encoded {key, {}} : Encoded {key, encodeImage(picture)};
    }, [this, job, skip](const Encoded &e) {
      if (job != m_pushJob || m_requestId.isEmpty() || e.key.isEmpty() || e.key == skip) {
        return;
      }
      ++m_writeJob;
      synced({}, e.key);
      if (e.data.isEmpty()) {
        emit truncated();
        return;
      }
      pb::ClipboardText msg;
      msg.setRequestId(m_requestId);
      msg.setImage(e.data);
      msg.setSeq(++m_seq);
      whenDone(ipc().PushClipboard(msg), this, [](QGrpcCallReply *reply, const QGrpcStatus &status) {
        auto r = reply->read<pb::Result>();
        if (!status.isOk() || !r || !r->code().isEmpty()) {
          qInfo() << "meridiandesk: 复制的图片没同步过去" << (r ? r->code() : status.message());
        }
      });
    });
  }

}  // namespace meridiandesk::app
