// meridiandesk_host.h 的实现：QtGrpc 客户端跑在自己的线程里，对外的阻塞调用经 invokeMethod 投递过去、用 promise 等结果。
// 线程里自己建 QCoreApplication 再 exec：Qt 的事件循环（含 QThread::exec）没有 QCoreApplication 就不转，
// 而我们的 Sunshine 构建关了托盘（ADR 0001 D-S2-4），进程里没有别的 Qt。所以这个模块必须是进程里唯一建 QCoreApplication 的地方。
// 不用 Q_OBJECT：Sunshine 的 CMake 没开 AUTOMOC，这里只用普通 QObject 当事件上下文，信号都接 lambda。
#include "meridiandesk_host.h"

#include <QCoreApplication>
#include <QGrpcCallOptions>
#include <QGrpcHttp2Channel>
#include <QTimer>
#include <QUrl>

#include <atomic>
#include <cstdlib>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

#include "hostctl.qpb.h"
#include "hostctl_client.grpc.qpb.h"

#ifdef _WIN32
  #ifndef NOMINMAX
    #define NOMINMAX  // windows.h 的 min/max 宏会弄坏 Qt 头文件里的 std::min / std::max
  #endif
  #include <windows.h>
#endif
#ifdef __APPLE__
  #include "meridiandesk_host_mac.h"

  #include <csignal>
#endif

namespace meridiandesk::host {

  namespace pb = meridiandesk::hostctl::v1;
  using namespace std::chrono_literals;

  namespace {

    // 指令流断开后多久重连。组网服务重启要几秒，1 秒重试一次足够快，也不会刷屏。
    constexpr auto resubscribe_delay = 1s;
    // 多久重新列一次显示器（插拔、改分辨率后控制端的显示器菜单要跟上）。只在没人推流时真列（见 list_displays），
    // Win 上每次要试一遍桌面复制，几十毫秒，10 秒一次不显眼
    constexpr auto displays_poll = 10s;
    // Mac 多久查一次屏幕录制、辅助功能（需求 003）：和主界面 HostModel 的 2 秒轮询一样，用户在系统设置里一打开开关，
    // 向导最多 4 秒打勾
    constexpr auto permissions_poll = 2s;

    struct state_t {
      std::thread thread;
      QObject *ctx = nullptr;  // 在内部线程里创建，所有 QtGrpc 对象都在那个线程里创建和使用
      pb::HostCtl::Client *client = nullptr;
      std::unique_ptr<QGrpcServerStream> commands;
      callbacks_t cb;
      std::atomic<bool> subscribed {false};
      std::once_flag once;
      std::mutex displays_mu;  // reported 在内部线程里写，capture_position 在 Sunshine 的 HTTP 线程里读
      std::vector<display_t> reported;  // 上次组网服务收下的显示器列表
      bool reported_ok = false;  // 这次订阅后组网服务收过列表没有（组网服务重启后要重报）
      int perms_reported = -1;  // 上次组网服务收下的权限（两位：屏幕录制、辅助功能），-1 表示这次订阅后还没报过
      bool screen_at_start = true;  // 推流进程启动时有没有屏幕录制权限（Sunshine 只在启动时查一次）
      bool ax_at_start = true;  // 推流进程启动时有没有辅助功能权限（本进程里的查询结果会缓存，见 meridiandesk_host_mac.cpp）
    };

    state_t &st() {
      static auto *s = new state_t;  // 故意不析构：进程退出时 Qt 线程的析构顺序不可控
      return *s;
    }

    /// 在内部线程里执行 f，等它把结果交给 promise。
    template<class T, class F>
    std::optional<T> run_sync(F f, std::chrono::milliseconds timeout) {
      auto p = std::make_shared<std::promise<T>>();
      auto fut = p->get_future();
      QMetaObject::invokeMethod(st().ctx, [p, f] { f(p); }, Qt::QueuedConnection);
      if (fut.wait_for(timeout) != std::future_status::ready) {
        return std::nullopt;
      }
      return fut.get();
    }

    /// 一元调用结束时调 f(reply, status)，然后释放 reply（不能让 lambda 持有自己的 shared_ptr，那会循环引用、永不释放）。
    template<class F>
    void when_done(std::unique_ptr<QGrpcCallReply> r, F f) {
      auto *reply = r.release();
      QObject::connect(reply, &QGrpcCallReply::finished, st().ctx, [reply, f](const QGrpcStatus &status) {
        f(reply, status);
        reply->deleteLater();
      });
    }

    void log(const std::string &line) {
      if (st().cb.log) {
        st().cb.log(line);
      }
    }

    void subscribe();

    /// 列一次显示器，和上次报的不一样（或这次订阅后还没报过）就报给组网服务（hostctl.ReportDisplays）。在内部线程里调用。
    void report_displays() {
      auto &s = st();
      if (!s.cb.list_displays || !s.subscribed) {
        return;
      }
#ifdef _WIN32
      // 在一个新开的线程里列，不在这个 Qt 线程里列：Sunshine 列显示器前先把线程切到当前输入桌面（SetThreadDesktop），
      // 而 Qt 的事件循环在本线程建了隐藏窗口，Windows 不许带窗口的线程切桌面（0xAA ERROR_BUSY）。结果是日志每 10 秒一行
      // “Failed to sync desktop to thread”（2026-12-13 DESKTOP-4L4MS43 的 0.1.40 日志），锁屏、UAC 时列的也可能不是用户看到的那张桌面。
      // 新线程没有窗口，切得过去；10 秒一次，开线程的开销可以忽略。
      std::optional<std::vector<display_t>> list;
      std::thread([&list, &s] { list = s.cb.list_displays(); }).join();
#else
      auto list = s.cb.list_displays();
#endif
      if (!list) {
        return;  // 正在推流：下次再列
      }
      {
        std::lock_guard lock(s.displays_mu);
        if (s.reported_ok && *list == s.reported) {
          return;
        }
      }
      pb::Displays msg;
      QList<pb::Display> out;
      for (size_t i = 0; i < list->size(); ++i) {
        pb::Display d;
        d.setIndex(static_cast<quint32>(i + 1));  // 从 1 起：0 在 hostctl 里表示“主显示器”
        d.setPrimary((*list)[i].primary);
        d.setWidth((*list)[i].width);
        d.setHeight((*list)[i].height);
        out.append(d);
      }
      msg.setDisplays(out);
      when_done(s.client->ReportDisplays(msg), [list = *list](QGrpcCallReply *, const QGrpcStatus &status) {
        if (!status.isOk()) {
          return;  // 下次再报
        }
        auto &s = st();
        std::lock_guard lock(s.displays_mu);
        s.reported = list;
        s.reported_ok = true;
        log("已回报显示器 " + std::to_string(list.size()) + " 块");
      });
    }

#ifdef __APPLE__
    /// 查一次本进程的屏幕录制、辅助功能，变了（或这次订阅后还没报过）就报给组网服务（hostctl.ReportPermissions）。在内部线程里调用。
    /// 启动时没有屏幕录制、现在有了：Sunshine 启动时没拿到权限就不采集（platform/macos/misc.mm 的 init），
    /// 报完就按 Ctrl+C 的路子正常退出，组网服务的守护 1 秒后重新拉起，新进程就能采集了。用户不用自己重启什么。
    void report_permissions() {
      auto &s = st();
      if (!s.subscribed) {
        return;
      }
      const bool screen = mac::screen_recording();
      const bool ax = mac::accessibility();
      const int now = (screen ? 1 : 0) | (ax ? 2 : 0);
      if (now == s.perms_reported) {
        return;
      }
      pb::Permissions msg;
      msg.setScreenRecording(screen);
      msg.setAccessibility(ax);
      when_done(s.client->ReportPermissions(msg), [now, screen](QGrpcCallReply *, const QGrpcStatus &status) {
        if (!status.isOk()) {
          return;  // 下次再报
        }
        auto &s = st();
        s.perms_reported = now;
        log(std::string("已回报权限：屏幕录制=") + (screen ? "有" : "没有") + " 辅助功能=" + ((now & 2) ? "有" : "没有"));
        if (screen && !s.screen_at_start) {
          log("屏幕录制刚授权，重启推流进程让采集生效");
          std::raise(SIGINT);
        } else if ((now & 2) && !s.ax_at_start) {
          // 授权前起的进程里，辅助功能的结果是缓存的“没有”，注入键盘鼠标也可能按缓存被拒：重启后新进程一开始就有
          log("辅助功能刚授权，重启推流进程让键盘鼠标生效");
          std::raise(SIGINT);
        }
      });
    }
#endif

    void on_commands_finished() {
      auto &s = st();
      bool was = s.subscribed.exchange(false);
      {
        std::lock_guard lock(s.displays_mu);
        s.reported_ok = false;  // 组网服务可能重启了，订阅上后重报
      }
      s.perms_reported = -1;
      if (was && s.cb.lost) {
        s.cb.lost();  // F2：组网服务不在了，就不能还有画面在推
      }
      QTimer::singleShot(resubscribe_delay, s.ctx, [] { subscribe(); });
    }

    void subscribe() {
      auto &s = st();
      s.commands = s.client->Commands(pb::Empty());
      auto *stream = s.commands.get();
      QObject::connect(stream, &QGrpcServerStream::messageReceived, s.ctx, [stream] {
        auto m = stream->read<pb::HostCommand>();
        if (!m) {
          return;
        }
        auto &cb = st().cb;
        if (m->hasKickClientCertSha256()) {
          if (cb.kick) {
            cb.kick(m->kickClientCertSha256().toStdString());
          }
        } else if (m->hasSwitchDisplayIndex()) {
          auto pos = capture_position(m->switchDisplayIndex());
          if (cb.switch_display && pos) {
            cb.switch_display(*pos);
          }
        } else if (m->hasSubmitPin()) {
          if (cb.submit_pin) {
            cb.submit_pin(m->submitPin().pairingId().toStdString(), m->submitPin().pin().toStdString());
          } else {
            pairing_finished(m->submitPin().pairingId().toStdString(), false, "", "UNAVAILABLE");
          }
        }
      });
      QObject::connect(stream, &QGrpcServerStream::finished, s.ctx, [](const QGrpcStatus &status) {
        log("hostctl 指令流断开：" + status.message().toStdString());
        on_commands_finished();
      });
      // 服务端流没有“已建立”信号：在同一条 HTTP/2 连接上紧接着做一次一元调用，它成功了说明连接通了、
      // 指令流的请求已经先发出去，这时才算订阅上（之前 authorize 一律拒绝）。
      when_done(s.client->GetServerIdentity(pb::Empty()), [stream](QGrpcCallReply *, const QGrpcStatus &status) {
        if (!status.isOk()) {
          log("hostctl 连不上：" + status.message().toStdString());
        }
        if (status.isOk() && st().commands.get() == stream) {
          log("hostctl 指令流已订阅");
          st().subscribed = true;
          report_displays();
#ifdef __APPLE__
          report_permissions();
#endif
        }
      });
    }

  }  // namespace

  std::string channel_url() {
    if (const char *e = std::getenv("MERIDIANDESK_HOSTCTL"); e && *e) {
      return e;
    }
#ifdef _WIN32
    return "unix://meridiandesk-host";
#else
    return "unix:///var/run/meridiandesk-host.sock";
#endif
  }

  void start(callbacks_t cb) {
    auto &s = st();
    std::call_once(s.once, [&] {
      s.cb = std::move(cb);
#ifdef __APPLE__
      // Sunshine 在这之前已经查过一次屏幕录制（platf::init），这里同一时刻再查，结果相同
      s.screen_at_start = mac::screen_recording();
      s.ax_at_start = mac::accessibility();
      mac::register_in_settings();
#endif
      std::promise<void> ready;
      auto ready_f = ready.get_future();
      s.thread = std::thread([&ready] {
        static int argc = 1;
        static char name[] = "meridiandesk-host";
        static char *argv[] = {name, nullptr};
        QCoreApplication app(argc, argv);
        auto &s = st();
        s.ctx = new QObject;
        s.client = new pb::HostCtl::Client(s.ctx);
        s.client->attachChannel(std::make_shared<QGrpcHttp2Channel>(QUrl(QString::fromStdString(channel_url()))));
        subscribe();
        auto *poll = new QTimer(s.ctx);
        QObject::connect(poll, &QTimer::timeout, s.ctx, [] { report_displays(); });
        poll->start(displays_poll);
#ifdef __APPLE__
        auto *perms = new QTimer(s.ctx);
        QObject::connect(perms, &QTimer::timeout, s.ctx, [] { report_permissions(); });
        perms->start(permissions_poll);
#endif
        ready.set_value();  // 这之后 ctx 可用，别的线程才能往里投递
        app.exec();
      });
      s.thread.detach();  // 和推流进程同生共死，不单独收尾
      ready_f.wait();
    });
  }

  bool subscribed() {
    return st().subscribed;
  }

  std::optional<identity_t> server_identity(std::chrono::milliseconds timeout) {
    if (!st().ctx) {
      return std::nullopt;  // 还没 start
    }
    auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
      auto r = run_sync<std::optional<identity_t>>([](auto p) {
        when_done(st().client->GetServerIdentity(pb::Empty()), [p](QGrpcCallReply *reply, const QGrpcStatus &status) {
          auto id = reply->read<pb::ServerIdentity>();
          if (!status.isOk() || !id || id->certPem().isEmpty()) {
            p->set_value(std::nullopt);
            return;
          }
          p->set_value(identity_t {id->certPem().toStdString(), id->keyPem().toStdString(), id->uniqueId().toStdString()});
        });
      }, 3s);
      if (r && *r) {
        return *r;
      }
      std::this_thread::sleep_for(500ms);
    }
    return std::nullopt;
  }

  namespace {
    /// 放行开流后、Sunshine 探测编码器和开始截屏前叫醒屏幕：闲置关屏后连过来，Mac 直接 503（没有亮着的显示器），
    /// Win 控制 Win 只看到黑屏（2026-12-12 用户：“win 控制 win 也是，黑屏了，不知道是不是没有唤醒”）。
    void wake_display() {
#ifdef __APPLE__
      mac::wake_display();
#elif defined(_WIN32)
      // 推流进程是控制台会话里的 SYSTEM 进程，调用这里的是网络线程：另起一个线程挂到当前输入桌面（可能是锁屏桌面）再动，
      // 不改网络线程自己的桌面。ES_DISPLAY_REQUIRED 重置关屏计时并点亮屏幕；再补一次不位移的鼠标移动，
      // 部分显示器只认真实输入才从省电里出来。都只是尽力而为，失败不影响开流。
      std::thread([] {
        if (HDESK desk = OpenInputDesktop(0, FALSE, GENERIC_ALL)) {
          SetThreadDesktop(desk);
          SetThreadExecutionState(ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
          INPUT in {};
          in.type = INPUT_MOUSE;
          in.mi.dwFlags = MOUSEEVENTF_MOVE;
          SendInput(1, &in, sizeof(in));
          CloseDesktop(desk);
        }
      }).join();
      std::this_thread::sleep_for(300ms);  // 让屏幕和桌面复制接口回过神，再去探测编码器
#endif
    }
  }  // namespace

  verdict_t authorize(const std::string &fp, const std::string &addr, const std::string &grant, bool is_launch) {
    if (!st().ctx || !subscribed()) {
      return {false, "UNAVAILABLE", 0};  // F2：重新订阅上之前拒绝新开流
    }
    const auto timeout = is_launch ? 3000ms : 1000ms;
    pb::AuthorizeStreamRequest req;
    req.setClientCertSha256(QString::fromStdString(fp));
    req.setClientAddress(QString::fromStdString(addr));
    req.setGrantToken(QString::fromStdString(grant));
    req.setIsLaunch(is_launch);
    auto r = run_sync<verdict_t>([req, timeout](auto p) {
      QGrpcCallOptions opt;
      opt.setDeadlineTimeout(timeout);
      when_done(st().client->AuthorizeStream(req, opt), [p](QGrpcCallReply *reply, const QGrpcStatus &status) {
        auto v = reply->read<pb::AuthorizeStreamReply>();
        if (!status.isOk() || !v) {
          p->set_value({false, "UNAVAILABLE", 0});
          return;
        }
        p->set_value({v->allowed(), v->code().toStdString(), v->displayIndex()});
      });
    }, timeout + 500ms);
    if (r && r->allowed && is_launch) {
      wake_display();
    }
    return r.value_or(verdict_t {false, "UNAVAILABLE", 0});
  }

  void stream_ended(const std::string &fp, bool graceful) {
    if (!st().ctx) {
      return;
    }
    pb::StreamEndedRequest req;
    req.setClientCertSha256(QString::fromStdString(fp));
    req.setGraceful(graceful);
    QMetaObject::invokeMethod(st().ctx, [req] {
      when_done(st().client->StreamEnded(req), [](QGrpcCallReply *, const QGrpcStatus &) {});
    }, Qt::QueuedConnection);
  }

  std::optional<int> capture_position(uint32_t display_index) {
    auto &s = st();
    std::lock_guard lock(s.displays_mu);
    if (display_index == 0) {
      for (size_t i = 0; i < s.reported.size(); ++i) {
        if (s.reported[i].primary) {
          return static_cast<int>(i);
        }
      }
      return std::nullopt;
    }
    if (display_index <= s.reported.size()) {
      return static_cast<int>(display_index - 1);
    }
    return std::nullopt;
  }

  bool pin_requested(const std::string &pairing_id, const std::string &name, const std::string &addr) {
    if (!st().ctx || !subscribed()) {
      return false;  // 组网服务不在就没人能核对是不是本机主人，也没人能输 PIN
    }
    pb::PinRequest req;
    req.setPairingId(QString::fromStdString(pairing_id));
    req.setClientName(QString::fromStdString(name));
    req.setClientAddress(QString::fromStdString(addr));
    auto r = run_sync<bool>([req](auto p) {
      QGrpcCallOptions opt;
      opt.setDeadlineTimeout(2000ms);
      when_done(st().client->PinRequested(req, opt), [p](QGrpcCallReply *reply, const QGrpcStatus &status) {
        auto v = reply->read<pb::Result>();
        p->set_value(status.isOk() && v && v->code().isEmpty());
      });
    }, 2500ms);
    return r.value_or(false);
  }

  void pairing_finished(const std::string &pairing_id, bool ok, const std::string &fp, const std::string &code) {
    if (!st().ctx) {
      return;
    }
    pb::PairingResult req;
    req.setPairingId(QString::fromStdString(pairing_id));
    req.setOk(ok);
    req.setClientCertSha256(QString::fromStdString(fp));
    req.setCode(QString::fromStdString(code));
    QMetaObject::invokeMethod(st().ctx, [req] {
      when_done(st().client->PairingFinished(req), [](QGrpcCallReply *, const QGrpcStatus &) {});
    }, Qt::QueuedConnection);
  }

  void kicked(const std::string &fp) {
    if (!st().ctx) {
      return;
    }
    pb::KickedRequest req;
    req.setClientCertSha256(QString::fromStdString(fp));
    QMetaObject::invokeMethod(st().ctx, [req] {
      when_done(st().client->Kicked(req), [](QGrpcCallReply *, const QGrpcStatus &) {});
    }, Qt::QueuedConnection);
  }

}  // namespace meridiandesk::host
