// 剪贴板同步的实现（clipboardsync.h）。
#include "clipboardsync.h"

#include <QBuffer>
#include <QClipboard>
#include <QCryptographicHash>
#include <QImage>
#include <QDebug>
#include <QGuiApplication>
#include <QMimeData>
#include <QTimer>
#include <QUrl>
#include <algorithm>

#include "../ipc/ipcclient.h"

namespace meridiandesk::app {

  namespace {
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
  }  // namespace

  ClipboardSync::ClipboardSync(QObject *parent):
      QObject(parent) {
    // 只看系统剪贴板（QClipboard::Clipboard）：Linux 的选中区（Selection）不算“复制”
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &ClipboardSync::onChanged);
  }

  void ClipboardSync::setRequestId(const QString &requestId) {
    m_requestId = requestId;
    if (requestId.isEmpty()) {
      m_last.clear();
    }
  }

  void ClipboardSync::write(const QString &text) {
    m_last = text;
    m_pending = text;
    m_tries = 0;
    tryWrite();
  }

  void ClipboardSync::tryWrite() {
    // 剪贴板同一时刻只能被一个程序打开：别的程序（剪贴板历史、远程工具）正占着时，Qt 重试几下就放弃、也不报错，
    // 对方复制的文字就丢了（2026-12-11 实测本机剪贴板被占了几秒，Qt 日志“Unable to obtain clipboard”）。
    // 写完读回来核对，不对就隔 300 毫秒再写，最多 10 次（3 秒）；期间又来了新的就只写新的
    QClipboard *clipboard = QGuiApplication::clipboard();
    clipboard->setText(m_pending);
    if (clipboard->text() == m_pending) {
      qInfo() << "meridiandesk: 写入对方复制的文字，字数" << m_pending.size() << "试了" << m_tries + 1 << "次";  // 只记字数
      m_pending.clear();
      return;
    }
    if (++m_tries >= 10) {
      qWarning() << "meridiandesk: 对方复制的文字没写进去（被别的程序占着），字数" << m_pending.size();
      m_pending.clear();
      return;
    }
    QTimer::singleShot(300, this, [this] {
      if (!m_pending.isEmpty()) {
        tryWrite();
      }
    });
  }

  void ClipboardSync::writeImage(const QByteArray &data) {
    const QImage image = QImage::fromData(data);
    if (image.isNull()) {
      qInfo() << "meridiandesk: 对方复制的图片解不开，字节数" << data.size();
      return;
    }
    m_lastImage = imageKey(image);
    m_last.clear();
    QGuiApplication::clipboard()->setImage(image);
    qInfo() << "meridiandesk: 写入对方复制的图片" << image.width() << "x" << image.height();  // 只记尺寸
  }

  void ClipboardSync::pushCurrent() {
    onChanged();
  }

  void ClipboardSync::onChanged() {
    // 在资源管理器里复制的文件：系统也给一份路径文本，同步过去只会用本机路径盖掉对方的剪贴板，对方用不上。
    // 控制端复制文件多半是要粘进串流工具条的“文件传输”面板（R-035），更不该动被控端的剪贴板
    const QMimeData *mime = QGuiApplication::clipboard()->mimeData();
    const QList<QUrl> urls = mime && mime->hasUrls() ? mime->urls() : QList<QUrl>();  // 存一份：urls() 每次返回新列表
    if (!urls.isEmpty() && std::all_of(urls.cbegin(), urls.cend(), [](const QUrl &u) { return u.isLocalFile(); })) {
      return;
    }
    const QString text = QGuiApplication::clipboard()->text();
    // 截图工具截的图：剪贴板里只有图片没有文字（用户 2026-12-11 要能在对方 Ctrl+V 粘出来）。有文字的（表格、网页）仍只同步文字
    if (text.isEmpty() && mime && mime->hasImage() && !m_requestId.isEmpty()) {
      const QImage image = QGuiApplication::clipboard()->image();
      const QByteArray key = image.isNull() ? QByteArray() : imageKey(image);
      if (key.isEmpty() || key == m_lastImage) {
        return;
      }
      m_lastImage = key;
      m_last.clear();
      const QByteArray data = encodeImage(image);
      if (data.isEmpty()) {
        emit truncated();
        return;
      }
      pb::ClipboardText msg;
      msg.setRequestId(m_requestId);
      msg.setImage(data);
      msg.setSeq(++m_seq);
      whenDone(ipc().PushClipboard(msg), this, [](QGrpcCallReply *reply, const QGrpcStatus &status) {
        auto r = reply->read<pb::Result>();
        if (!status.isOk() || !r || !r->code().isEmpty()) {
          qInfo() << "meridiandesk: 复制的图片没同步过去" << (r ? r->code() : status.message());
        }
      });
      return;
    }
    // 图片、文件等没有文本的复制不同步（U-9 只文本）；刚替对方写进去的、刚推过的不再推
    if (m_requestId.isEmpty() || text.isEmpty() || text == m_last) {
      return;
    }
    m_last = text;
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

}  // namespace meridiandesk::app
