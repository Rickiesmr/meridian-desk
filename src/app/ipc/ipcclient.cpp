// 本机接口客户端的实现：选地址、建共用客户端、错误码转界面文字（ipcclient.h）。
#include "ipcclient.h"

#include <QCoreApplication>
#include <QGrpcHttp2Channel>
#include <QHash>
#include <QUrl>

namespace onedesk::app {

  QString ipcUrl() {
    QString env = qEnvironmentVariable("ONEDESK_IPC");
    if (!env.isEmpty()) {
      return env.contains("://") ? env : "http://" + env;
    }
#ifdef Q_OS_WIN
    return "unix://onedesk";
#else
    return "unix:///var/run/onedesk.sock";
#endif
  }

  pb::Onedesk::Client &ipc() {
    // 挂在 QCoreApplication 下，进程退出时随它释放；连不上时每次调用各自失败
    static auto *client = [] {
      auto *c = new pb::Onedesk::Client(QCoreApplication::instance());
      c->attachChannel(std::make_shared<QGrpcHttp2Channel>(QUrl(ipcUrl())));
      return c;
    }();
    return *client;
  }

  void resetIpcChannel() {
    ipc().attachChannel(std::make_shared<QGrpcHttp2Channel>(QUrl(ipcUrl())));
  }

  QString codeText(const QString &code, const QString &detail) {
    // 文字和 src/protocol/errors.md「错误码」表逐条对应；改文字先改那张表
    static const QHash<QString, const char *> texts {
      {"BUSY", QT_TRANSLATE_NOOP("codes", "正在被 %1 控制")},
      {"DENIED", QT_TRANSLATE_NOOP("codes", "对方拒绝")},
      {"NO_ANSWER", QT_TRANSLATE_NOOP("codes", "无人响应")},
      {"CANCELED", QT_TRANSLATE_NOOP("codes", "已取消请求")},
      {"NOT_OPEN", QT_TRANSLATE_NOOP("codes", "未开放控制")},
      {"MISSING_PERMISSION", QT_TRANSLATE_NOOP("codes", "那台电脑缺少系统权限")},
      {"WAITING_LOGIN", QT_TRANSLATE_NOOP("codes", "等待本机登录")},
      {"VERSION_TOO_OLD", QT_TRANSLATE_NOOP("codes", "版本过旧，需升级到 ≥ %1")},
      {"PERMISSION_DENIED", QT_TRANSLATE_NOOP("codes", "无权操作")},
      {"CONSOLE_ONLY", QT_TRANSLATE_NOOP("codes", "要在这台电脑前操作")},
      {"IN_SESSION", QT_TRANSLATE_NOOP("codes", "正在被控制，结束后再改")},
      {"BANNER_FAILED", QT_TRANSLATE_NOOP("codes", "被控端提示条没能显示，为安全起见没有连接")},
      {"HOST_ABNORMAL", QT_TRANSLATE_NOOP("codes", "推流服务异常")},
      {"RECONNECT_TIMEOUT", QT_TRANSLATE_NOOP("codes", "60 秒内没能重新连上")},
      {"FALLBACK_OFF", QT_TRANSLATE_NOOP("codes", "那台电脑未开启兜底远程桌面：要先在那台电脑的「本机设置」里开启")},
      {"FALLBACK_UNSUPPORTED", QT_TRANSLATE_NOOP("codes", "不支持：系统没有远程桌面服务")},
      {"PIN_WRONG", QT_TRANSLATE_NOOP("codes", "PIN 不正确")},
      {"ENDED_BY_HOST", QT_TRANSLATE_NOOP("codes", "对方断开了控制")},
      {"SHARE_REVOKED", QT_TRANSLATE_NOOP("codes", "分享已收回")},
      {"RATE_LIMITED", QT_TRANSLATE_NOOP("codes", "请求太频繁，稍后再试")},
      {"GRANT_INVALID", QT_TRANSLATE_NOOP("codes", "放行已失效，请重新连接")},
      {"NOT_IN_SESSION", QT_TRANSLATE_NOOP("codes", "没有进行中的会话")},
      {"FILE_TOO_LARGE", QT_TRANSLATE_NOOP("codes", "文件太大，一次最多发 2 GB")},
      {"TRANSFER_BROKEN", QT_TRANSLATE_NOOP("codes", "文件没发完，传输断了，请重新拖一次")},
      {"NAME_EMPTY", QT_TRANSLATE_NOOP("codes", "名字不能为空")},
      {"NAME_TOO_LONG", QT_TRANSLATE_NOOP("codes", "名字最多 63 个字")},
      {"NOT_SHARED", QT_TRANSLATE_NOOP("codes", "这台电脑没分享给这个人，不能对他打开“总是允许”")},
      {"UPDATE_DISABLED", QT_TRANSLATE_NOOP("codes", "这个版本是自己编的，不能自动更新：到发布页下载安装包")},
      {"UPDATE_SIGNATURE", QT_TRANSLATE_NOOP("codes", "更新包的签名不对，为安全起见没有安装")},
      {"UPDATE_DOWNGRADE", QT_TRANSLATE_NOOP("codes", "已经是最新版本")},
      {"UPDATE_HASH", QT_TRANSLATE_NOOP("codes", "下载的安装包和发布的不一致，为安全起见没有安装；再试一次")},
      {"UPDATE_FETCH", QT_TRANSLATE_NOOP("codes", "连不上发布页或下载中断，检查网络后再试")},
      {"UNAVAILABLE", QT_TRANSLATE_NOOP("codes", "连不上那台电脑的Meridian Desk")},
      {"INTERNAL", QT_TRANSLATE_NOOP("codes", "出了点问题，日志已记下；重试或重启Meridian Desk")},
    };
    const char *t = texts.value(code, texts.value("INTERNAL"));
    QString s = QCoreApplication::translate("codes", t);
    return s.contains("%1") ? s.arg(detail) : s;
  }

  QString sizeText(qint64 bytes) {
    if (bytes < 1024) {
      return QStringLiteral("%1 B").arg(bytes);
    }
    static const char *units[] = {"KB", "MB", "GB", "TB"};
    double v = double(bytes) / 1024;
    int u = 0;
    while (v >= 1024 && u < 3) {
      v /= 1024;
      ++u;
    }
    return QStringLiteral("%1 %2").arg(v, 0, 'f', 1).arg(QLatin1String(units[u]));
  }

}  // namespace onedesk::app
