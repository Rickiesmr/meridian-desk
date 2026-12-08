// onedesk_host.h 的实现：QtGrpc 客户端跑在自己的线程里，对外的阻塞调用经 invokeMethod 投递过去、用 promise 等结果。
// 线程里自己建 QCoreApplication 再 exec：Qt 的事件循环（含 QThread::exec）没有 QCoreApplication 就不转，
// 而我们的 Sunshine 构建关了托盘（ADR 0001 D-S2-4），进程里没有别的 Qt。所以这个模块必须是进程里唯一建 QCoreApplication 的地方。
// 不用 Q_OBJECT：Sunshine 的 CMake 没开 AUTOMOC，这里只用普通 QObject 当事件上下文，信号都接 lambda。
#include "onedesk_host.h"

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

namespace onedesk::host {

  namespace pb = onedesk::hostctl::v1;
  using namespace std::chrono_literals;

  namespace {

    // 指令流断开后多久重连。组网服务重启要几秒，1 秒重试一次足够快，也不会刷屏。
    constexpr auto resubscribe_delay = 1s;

    struct state_t {
      std::thread thread;
      QObject *ctx = nullptr;  // 在内部线程里创建，所有 QtGrpc 对象都在那个线程里创建和使用
      pb::HostCtl::Client *client = nullptr;
      std::unique_ptr<QGrpcServerStream> commands;
      callbacks_t cb;
      std::atomic<bool> subscribed {false};
      std::once_flag once;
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

    void on_commands_finished() {
      auto &s = st();
      bool was = s.subscribed.exchange(false);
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
          if (cb.switch_display) {
            cb.switch_display(m->switchDisplayIndex());
          }
        }
        // submit_pin 在 K-11 接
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
        }
      });
    }

  }  // namespace

  std::string channel_url() {
    if (const char *e = std::getenv("ONEDESK_HOSTCTL"); e && *e) {
      return e;
    }
#ifdef _WIN32
    return "unix://onedesk-host";
#else
    return "unix:///var/run/onedesk-host.sock";
#endif
  }

  void start(callbacks_t cb) {
    auto &s = st();
    std::call_once(s.once, [&] {
      s.cb = std::move(cb);
      std::promise<void> ready;
      auto ready_f = ready.get_future();
      s.thread = std::thread([&ready] {
        static int argc = 1;
        static char name[] = "onedesk-host";
        static char *argv[] = {name, nullptr};
        QCoreApplication app(argc, argv);
        auto &s = st();
        s.ctx = new QObject;
        s.client = new pb::HostCtl::Client(s.ctx);
        s.client->attachChannel(std::make_shared<QGrpcHttp2Channel>(QUrl(QString::fromStdString(channel_url()))));
        subscribe();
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

}  // namespace onedesk::host
