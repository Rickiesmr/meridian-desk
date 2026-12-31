// tabchannel.h 的实现。
#include "tabchannel.h"

#include <QJsonDocument>

namespace meridiandesk::app {

  void sendMessage(QLocalSocket *socket, const char *type, QJsonObject body) {
    if (socket && socket->state() == QLocalSocket::ConnectedState) {
      body.insert("t", QString::fromLatin1(type));
      socket->write(QJsonDocument(body).toJson(QJsonDocument::Compact) + '\n');
      socket->flush();  // 画面进程的主线程常被串流的事件循环占着，不等下一轮
    }
  }

  void onMessage(QLocalSocket *socket, QObject *context, std::function<void(const QString &, const QJsonObject &)> handle) {
    QObject::connect(socket, &QLocalSocket::readyRead, context, [socket, handle = std::move(handle)] {
      while (socket->canReadLine()) {
        const QJsonObject body = QJsonDocument::fromJson(socket->readLine()).object();
        if (!body.isEmpty()) {
          handle(body.value("t").toString(), body);
        }
      }
    });
  }

  QString tabAfter(const QVariantList &tabs, const QString &id, int by) {
    const int n = int(tabs.size());
    for (int i = 0; i < n; ++i) {
      if (tabs[i].toMap().value("id").toString() == id) {
        const QString other = tabs[((i + by) % n + n) % n].toMap().value("id").toString();
        return other == id ? QString() : other;
      }
    }
    return {};
  }

  QString tabInstead(const QVariantList &tabs, const QString &id) {
    const bool last = !tabs.isEmpty() && tabs.last().toMap().value("id").toString() == id;
    return tabAfter(tabs, id, last ? -1 : 1);
  }

}  // namespace meridiandesk::app
