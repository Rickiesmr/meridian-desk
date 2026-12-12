// ClipboardWatch 的实现：转发 QClipboard::dataChanged（R-029），复制文字（R-030）。
#include "clipboardwatch.h"

#include <QClipboard>
#include <QGuiApplication>

namespace meridiandesk::app {

  ClipboardWatch::ClipboardWatch(QObject *parent): QObject(parent) {
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &ClipboardWatch::textChanged);
  }

  QString ClipboardWatch::text() const {
    return QGuiApplication::clipboard()->text();
  }

  void ClipboardWatch::copy(const QString &text) {
    QGuiApplication::clipboard()->setText(text);
  }

}  // namespace meridiandesk::app
