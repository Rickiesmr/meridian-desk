// 主程序和画面进程之间的一根本机套接字（specs/006 design.md「进程和通信」）：一行一个 JSON，每条带 "t" 说是什么。
// 两头都是同一个安装包里的同一个程序，版本总是一样，所以不走 proto、也不做版本兼容。
#pragma once

#include <functional>
#include <QJsonObject>
#include <QLocalSocket>
#include <QVariantList>

namespace meridiandesk::app {

  /// 画面进程从这个环境变量知道自己是谁：<套接字名>/<标签编号>
  constexpr const char *kSessionEnv = "MERIDIANDESK_SESSION";

  /// 发一条；对方已经不在了就什么也不做
  void sendMessage(QLocalSocket *socket, const char *type, QJsonObject body = {});
  /// 每收到一条调一次 handle(类型, 内容)，context 没了就不再调。解不开的整条丢掉
  void onMessage(QLocalSocket *socket, QObject *context, std::function<void(const QString &, const QJsonObject &)> handle);
  /// 标签 id 在 tabs（每项有 "id"）里往后数 by 个是谁，到头绕回去；没有别的标签时为空
  QString tabAfter(const QVariantList &tabs, const QString &id, int by);
  /// 关掉 id 以后该换到谁：右边相邻的，它在最右就换左边的（R-606）；只有它一个时为空
  QString tabInstead(const QVariantList &tabs, const QString &id);

}  // namespace meridiandesk::app
