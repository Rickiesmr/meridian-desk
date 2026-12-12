// 内置 VNC 查看器的一次连接（vncsession.h）。
#include "vncsession.h"

#include <QDebug>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QPointer>

#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

extern "C" {
#include <rfb/rfbclient.h>
}

namespace meridiandesk::app {

  namespace {
    // 失败说明，和 src/protocol/errors.md「检查器说明」的 vnc_* 几行对应；改文字先改那张表
    QString textUnreachable() {
      return QObject::tr("连不上这台 Mac 的屏幕共享：确认它在线，并且在「系统设置 → 通用 → 共享」里打开了「屏幕共享」");
    }
    QString textBadLogin() {
      return QObject::tr("账号或密码不对：输入这台 Mac 的登录账号（用户名）和开机密码");
    }
    QString textNoArd() {
      return QObject::tr("这台 Mac 的屏幕共享不接受账号密码登录：在「屏幕共享」的设置里允许这台 Mac 的用户访问");
    }
    QString textClosed() {
      return QObject::tr("屏幕共享断开了：那台 Mac 可能睡眠、断网，或有人关了屏幕共享");
    }

    struct Input {
      bool isKey;
      quint32 a;  // 键：keysym；鼠标：x
      int b;      // 键：按下 1 / 松开 0；鼠标：y
      int c;      // 鼠标：按键掩码
    };

    // libvncclient 的日志是全局函数指针，按线程记下这次连接看到了什么，用来分清失败原因（它不把原因作为返回值给出来）
    struct LogSeen {
      bool unreachable = false;
      bool authFailed = false;
      bool noScheme = false;
      bool authSelected = false;
    };
    thread_local LogSeen *t_seen = nullptr;

    void classify(const char *line) {
      if (!t_seen) {
        return;
      }
      const std::string s(line);
      auto has = [&](const char *needle) { return s.find(needle) != std::string::npos; };
      if (has("Unable to connect")) {
        t_seen->unreachable = true;
      } else if (has("Selecting security type")) {
        t_seen->authSelected = true;
      } else if (has("authentication failed") || has("Authentication failed") || has("Authentication failure")
                 || (t_seen->authSelected && has("VNC connection failed"))) {
        t_seen->authFailed = true;
      } else if (has("Unknown authentication scheme") || has("No suitable")) {
        t_seen->noScheme = true;
      }
    }

    void logProc(const char *format, ...) {
      char buf[512];
      va_list args;
      va_start(args, format);
      std::vsnprintf(buf, sizeof buf, format, args);
      va_end(args);
      classify(buf);
      // 只记协议进度和错误；libvncclient 不打印账号密码
      qDebug().noquote() << "meridiandesk vnc:" << QString::fromUtf8(buf).trimmed();
    }

    std::once_flag g_logOnce;
    char g_tag;  // rfbClientSetClientData 的键，取地址用
  }  // namespace

  /// 界面线程和循环线程共用的状态。
  struct VncShared {
    QMutex mu;
    QPointer<VncSession> owner;  // 析构时置空；循环线程持锁投递，投递后对象没了 Qt 会丢弃那条事件
    QImage image;                // 当前画面（RGBX8888，和 libvncclient 默认的 32 位像素格式同序）
    std::vector<Input> inputs;
    std::atomic<bool> stop {false};
    std::string user, password;  // 交给认证后立刻抹掉
    QRect dirty;                 // 循环线程独有：这次收到的更新区域

    /// 在界面线程上对 owner 调 f(owner)。持锁投递：投递之后 owner 没了，Qt 会丢弃发给它的事件，f 不会被调到
    template<typename F>
    void post(F f) {
      QMutexLocker lock(&mu);
      if (VncSession *o = owner.data()) {
        QMetaObject::invokeMethod(o, [o, f] { f(o); }, Qt::QueuedConnection);
      }
    }

    void wipe() {
      std::fill(user.begin(), user.end(), '\0');
      std::fill(password.begin(), password.end(), '\0');
      user.clear();
      password.clear();
    }
  };

  namespace {
    VncShared *sharedOf(rfbClient *cl) {
      return static_cast<VncShared *>(rfbClientGetClientData(cl, &g_tag));
    }

    rfbCredential *getCredential(rfbClient *cl, int type) {
      VncShared *sh = sharedOf(cl);
      if (type != rfbCredentialTypeUser || !sh) {
        return nullptr;
      }
      // libvncclient 用完会 free()，所以用 malloc / strdup 分配（静态库和主界面都用 /MD，同一个 C 运行库的堆）
      auto *cred = static_cast<rfbCredential *>(std::calloc(1, sizeof(rfbCredential)));
      cred->userCredential.username = _strdup(sh->user.c_str());
      cred->userCredential.password = _strdup(sh->password.c_str());
      sh->wipe();
      return cred;
    }

    void gotUpdate(rfbClient *cl, int x, int y, int w, int h) {
      if (VncShared *sh = sharedOf(cl)) {
        sh->dirty |= QRect(x, y, w, h);
      }
    }

    // 把这一轮的脏区域从 libvncclient 的帧缓冲拷进共享图像；尺寸变了（对方换分辨率）就整张重建
    void flush(rfbClient *cl, VncShared *sh, QSize &size) {
      if (sh->dirty.isEmpty() || !cl->frameBuffer) {
        return;
      }
      const QSize now(cl->width, cl->height);
      const bool resized = now != size;
      {
        QMutexLocker lock(&sh->mu);
        if (resized) {
          sh->image = QImage(now, QImage::Format_RGBX8888);
          sh->dirty = QRect(QPoint(0, 0), now);
        }
        const QRect r = sh->dirty & QRect(QPoint(0, 0), now);
        const int stride = cl->width * 4;
        for (int y = r.top(); y <= r.bottom(); ++y) {
          std::memcpy(sh->image.scanLine(y) + r.left() * 4, cl->frameBuffer + y * stride + r.left() * 4, size_t(r.width()) * 4);
        }
      }
      sh->dirty = QRect();
      if (resized) {
        size = now;
        sh->post([now](VncSession *o) { o->applyFrameSize(now); });
      }
      sh->post([](VncSession *o) { emit o->frameUpdated(); });
    }

    void drainInputs(rfbClient *cl, VncShared *sh) {
      std::vector<Input> in;
      {
        QMutexLocker lock(&sh->mu);
        in.swap(sh->inputs);
      }
      for (const Input &e : in) {
        if (e.isKey) {
          SendKeyEvent(cl, e.a, e.b ? TRUE : FALSE);
        } else {
          SendPointerEvent(cl, int(e.a), e.b, e.c);
        }
      }
    }

    // 循环线程：连接、认证、收画面、发键鼠，直到对方断开或界面要求停下
    void run(std::shared_ptr<VncShared> sh, std::string host, int port) {
      LogSeen seen;
      t_seen = &seen;
      auto report = [&](const QString &state, const QString &message) {
        sh->post([state, message](VncSession *o) { o->applyState(state, message); });
      };

      rfbClient *cl = rfbGetClient(8, 3, 4);  // 32 位真彩，默认红 0 绿 8 蓝 16 = 内存里 RGBX
      rfbClientSetClientData(cl, &g_tag, sh.get());
      cl->GetCredential = getCredential;
      cl->GotFrameBufferUpdate = gotUpdate;
      cl->canHandleNewFBSize = TRUE;
      cl->connectTimeout = 10;
      cl->readTimeout = 30;
      // ZRLE 靠 Qt 的 zlib；Retina 屏原始像素一帧 20 MB，组网中继时很慢
      cl->appData.encodingsString = "copyrect zrle hextile raw";
      static const uint32_t schemes[] = {rfbARD};
      SetClientAuthSchemes(cl, schemes, 1);
      cl->serverHost = _strdup(host.c_str());
      cl->serverPort = port;

      int argc = 0;
      if (!rfbInitClient(cl, &argc, nullptr)) {  // 失败时它自己释放 cl
        sh->wipe();
        t_seen = nullptr;
        report("failed", seen.authFailed ? textBadLogin() : seen.noScheme ? textNoArd() : textUnreachable());
        return;
      }
      sh->wipe();
      report("connected", QString());

      QSize size;
      bool lost = false;
      while (!sh->stop.load()) {
        const int n = WaitForMessage(cl, 30000);  // 30 毫秒：键鼠最多等这么久发出
        if (n < 0 || (n > 0 && !HandleRFBServerMessage(cl))) {
          lost = true;
          break;
        }
        flush(cl, sh.get(), size);
        drainInputs(cl, sh.get());
      }
      t_seen = nullptr;
      if (cl->frameBuffer) {
        std::free(cl->frameBuffer);  // rfbClientCleanup 不释放帧缓冲
        cl->frameBuffer = nullptr;
      }
      rfbClientCleanup(cl);
      if (lost && !sh->stop.load()) {
        report("closed", textClosed());
      }
    }
  }  // namespace

  VncSession::VncSession(QObject *parent): QObject(parent) {
    std::call_once(g_logOnce, [] {
      rfbClientLog = logProc;
      rfbClientErr = logProc;
    });
  }

  VncSession::~VncSession() {
    close();
  }

  void VncSession::open(const QString &address, const QString &user, const QString &password) {
    close();
    // 地址可带端口（开发时连本机的假屏幕共享 tools/dev/fake_vnc.py）；组网地址是 IPv4，不处理 IPv6 的方括号写法
    QString host = address;
    int port = 5900;
    const int colon = address.lastIndexOf(':');
    if (colon > 0) {
      host = address.left(colon);
      port = address.mid(colon + 1).toInt();
    }
    m_shared = std::make_shared<VncShared>();
    m_shared->owner = this;
    m_shared->user = user.toStdString();
    m_shared->password = password.toStdString();
    applyState("connecting", QString());
    std::thread(run, m_shared, host.toStdString(), port).detach();
  }

  void VncSession::close() {
    if (!m_shared) {
      return;
    }
    m_shared->stop = true;
    {
      QMutexLocker lock(&m_shared->mu);
      m_shared->owner = nullptr;  // 线程之后的通知都丢掉；它最多再等 30 毫秒（或连接超时 10 秒）自己收尾
    }
    m_shared.reset();
    if (m_state == "connecting" || m_state == "connected") {
      applyState("idle", QString());
    }
  }

  void VncSession::pointer(int x, int y, int buttons) {
    if (!m_shared || m_state != "connected") {
      return;
    }
    QMutexLocker lock(&m_shared->mu);
    m_shared->inputs.push_back({false, quint32(qMax(0, x)), qMax(0, y), buttons});
  }

  void VncSession::key(quint32 keysym, bool down) {
    if (!m_shared || m_state != "connected") {
      return;
    }
    QMutexLocker lock(&m_shared->mu);
    m_shared->inputs.push_back({true, keysym, down ? 1 : 0, 0});
  }

  void VncSession::paintFrame(QPainter *painter, const QRectF &target) const {
    if (!m_shared) {
      return;
    }
    QMutexLocker lock(&m_shared->mu);
    if (!m_shared->image.isNull()) {
      painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
      painter->drawImage(target, m_shared->image);
    }
  }

  void VncSession::applyFrameSize(const QSize &size) {
    if (size != m_frameSize) {
      m_frameSize = size;
      emit frameSizeChanged();
    }
  }

  void VncSession::applyState(const QString &state, const QString &message) {
    if (state == m_state && message == m_message) {
      return;
    }
    m_state = state;
    m_message = message;
    emit stateChanged();
  }

}  // namespace meridiandesk::app
