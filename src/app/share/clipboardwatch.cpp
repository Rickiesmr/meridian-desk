// ClipboardWatch 的实现：转发 QClipboard::dataChanged（R-029）。
#include "clipboardwatch.h"

#include <QClipboard>
#include <QGuiApplication>

namespace onedesk::app {

  ClipboardWatch::ClipboardWatch(QObject *parent): QObject(parent) {
    connect(QGuiApplication::clipboard(), &QClipboard::dataChanged, this, &ClipboardWatch::textChanged);
  }

  QString ClipboardWatch::text() const {
    return QGuiApplication::clipboard()->text();
  }

}  // namespace onedesk::app
