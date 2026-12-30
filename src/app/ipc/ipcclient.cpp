// 本机接口客户端的实现：选地址、建共用客户端、错误码转界面文字（ipcclient.h）。
#include "ipcclient.h"

#include <QCoreApplication>
#include <QGrpcHttp2Channel>
#include <QHash>
#include <QUrl>

namespace meridiandesk::app {

  QString ipcUrl() {
    QString env = qEnvironmentVariable("MERIDIANDESK_IPC");
    if (!env.isEmpty()) {
      return env.contains("://") ? env : "http://" + env;
    }
#ifdef Q_OS_WIN
    return "unix://meridiandesk";
#else
    return "unix:///var/run/meridiandesk.sock";
#endif
  }

  pb::MeridianDesk::Client &ipc() {
    // 挂在 QCoreApplication 下，进程退出时随它释放；连不上时每次调用各自失败
    static auto *client = [] {
      auto *c = new pb::MeridianDesk::Client(QCoreApplication::instance());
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
      {"MUTUAL_CONTROL", QT_TRANSLATE_NOOP("codes", "这两台电脑正在连接：一台控制另一台时不能反过来控制，先断开再连")},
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
      {"LOGOUT_FAILED", QT_TRANSLATE_NOOP("codes", "没能退出登录：连不上 Tailscale 的服务器，检查网络后再试")},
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
      {"UPDATE_DISABLED", QT_TRANSLATE_NOOP("codes", "这个安装包没开通自动更新：新版本先手动安装；装上开通了自动更新的安装包以后，这里才能一键更新")},
      {"UPDATE_SIGNATURE", QT_TRANSLATE_NOOP("codes", "更新包的签名不对，为安全起见没有安装")},
      {"UPDATE_DOWNGRADE", QT_TRANSLATE_NOOP("codes", "已经是最新版本")},
      {"UPDATE_HASH", QT_TRANSLATE_NOOP("codes", "下载的安装包和发布的不一致，为安全起见没有安装；再试一次")},
      {"UPDATE_FETCH", QT_TRANSLATE_NOOP("codes", "连不上发布页或下载中断，检查网络后再试")},
      {"UNAVAILABLE", QT_TRANSLATE_NOOP("codes", "连不上那台电脑的Meridian Desk")},
      {"SAVE_FAILED", QT_TRANSLATE_NOOP("codes", "没存上，还是原来的样子：看看这台电脑的磁盘空间，再点一次")},
      {"INTERNAL", QT_TRANSLATE_NOOP("codes", "出了点问题，日志已记下；重试或重启Meridian Desk")},
      {"PAIRING_NOT_FOUND", QT_TRANSLATE_NOOP("codes", "iPhone 没在等配对：先在 iPhone 的 Moonlight 里添加这台电脑，它显示 PIN 后再输入")},
      {"TOO_LARGE", QT_TRANSLATE_NOOP("codes", "复制的内容太大，只同步了前 1 MB")},
      {"FILE_GONE", QT_TRANSLATE_NOOP("codes", "对方已经移除了这个文件")},
      {"TOO_MANY_FILES", QT_TRANSLATE_NOOP("codes", "最多放 50 个文件，先移除一些")},
      {"NO_DISPLAY", QT_TRANSLATE_NOOP("codes", "那台电脑没有这块显示器了，可能刚拔掉：重新打开显示器菜单再选")},
      {"SCALE_UNSUPPORTED", QT_TRANSLATE_NOOP("codes", "那块屏幕现在没有这一档缩放：重新打开显示器面板再选")},
      {"SCALE_FAILED", QT_TRANSLATE_NOOP("codes", "没能改缩放：对方的系统没有接受")},
      // 文件传输窗口（R-047）
      {"HOST_LOCKED", QT_TRANSLATE_NOOP("codes", "对方锁屏了，或者还没登录：解锁后再传文件")},
      {"PATH_GONE", QT_TRANSLATE_NOOP("codes", "找不到这个文件或文件夹，可能被移走、删掉了：刷新一下再看")},
      {"NO_ACCESS", QT_TRANSLATE_NOOP("codes", "没有权限打开，或者正被别的程序占着")},
      {"DISK_FULL", QT_TRANSLATE_NOOP("codes", "磁盘空间不够：清理一下，或换个文件夹")},
      {"BAD_NAME", QT_TRANSLATE_NOOP("codes", "这个名字不能用")},
      {"NAME_TAKEN", QT_TRANSLATE_NOOP("codes", "已经有同名的文件，换个名字")},
      {"TRANSFER_LOST", QT_TRANSLATE_NOOP("codes", "传到一半对方的程序重启了：点「重试」从头再传")},
      {"NETWORK_PATH", QT_TRANSLATE_NOOP("codes", "不能直接传网络位置里的文件：先复制到这台电脑上再传")},
      {"SOURCE_CHANGED", QT_TRANSLATE_NOOP("codes", "文件在传的时候被改了：改完再点「重试」")},
      // 公网直连（R-036）
      {"CODE_INVALID", QT_TRANSLATE_NOOP("codes", "连接码不对：请让对方重新复制一次")},
      {"DIRECT_PIN_WRONG", QT_TRANSLATE_NOOP("codes", "PIN 不对，请向对方再确认一遍")},
      {"PIN_LOCKED", QT_TRANSLATE_NOOP("codes", "PIN 输错太多次，对方的 PIN 已经换了，10 分钟后再试")},
      {"CERT_MISMATCH", QT_TRANSLATE_NOOP("codes", "对方的证书和连接码对不上：可能连错了电脑，或有人冒充")},
      {"DIRECT_UNREACHABLE", QT_TRANSLATE_NOOP("codes", "连不上对方：对方没开公网直连，或者光猫、路由器挡住了；两边都要有公网 IPv6")},
      {"NO_IPV6", QT_TRANSLATE_NOOP("codes", "这台电脑没有公网 IPv6 地址：光猫或路由器没开 IPv6，或运营商没给")},
      {"DIRECT_ONE_WAY", QT_TRANSLATE_NOOP("codes", "公网直连时不能传文件，这台电脑复制的文字也同步不过去")},
      {"DIRECT_LISTEN_FAILED", QT_TRANSLATE_NOOP("codes", "公网直连的端口 47911 被别的程序占着")},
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

}  // namespace meridiandesk::app
