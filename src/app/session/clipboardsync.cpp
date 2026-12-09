// 剪贴板同步的实现（clipboardsync.h）。
#include "clipboardsync.h"

#include <QClipboard>
#include <QGuiApplication>

#include "../ipc/ipcclient.h"

namespace onedesk::app {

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
    QGuiApplication::clipboard()->setText(text);
  }

  void ClipboardSync::onChanged() {
    const QString text = QGuiApplication::clipboard()->text();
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
      }
      // 其他失败（会话刚结束、对方不在）不打扰用户：剪贴板同步是顺带的，失败只是这一次没同步
    });
  }

}  // namespace onedesk::app
