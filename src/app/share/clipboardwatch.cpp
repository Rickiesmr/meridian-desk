// ClipboardWatch 的实现：转发 QClipboard::dataChanged（R-029），复制文字（R-030）。
#include "clipboardwatch.h"

#include <QClipboard>
#include <QGuiApplication>

#include "../session/clipboardowner.h"

namespace meridiandesk::app {

  ClipboardWatch::ClipboardWatch(QObject *parent): QObject(parent) {
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &ClipboardWatch::textChanged);
  }

  QString ClipboardWatch::text() const {
    // 主窗口每次剪贴板变化都会来读（认邀请链接）：别的远程软件放的不读，会卡住整个界面
    return clipboardFromRemoteTool() ? QString() : QGuiApplication::clipboard()->text();
  }

  void ClipboardWatch::copy(const QString &text) {
    QGuiApplication::clipboard()->setText(text);
  }

}  // namespace meridiandesk::app
