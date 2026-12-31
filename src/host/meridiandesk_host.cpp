// meridiandesk_host.h 的实现：QtGrpc 客户端跑在自己的线程里，对外的阻塞调用经 invokeMethod 投递过去、用 promise 等结果。
// 线程里自己建 QCoreApplication 再 exec：Qt 的事件循环（含 QThread::exec）没有 QCoreApplication 就不转，
// 而我们的 Sunshine 构建关了托盘（ADR 0001 D-S2-4），进程里没有别的 Qt。所以这个模块必须是进程里唯一建 QCoreApplication 的地方。
// 不用 Q_OBJECT：Sunshine 的 CMake 没开 AUTOMOC，这里只用普通 QObject 当事件上下文，信号都接 lambda。
#include "meridiandesk_host.h"

#include <QCoreApplication>
#include <QGrpcCallOptions>
#include <QGrpcHttp2Channel>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <format>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

#include "hostctl.qpb.h"
#include "hostctl_client.grpc.qpb.h"
#include "scale_session.h"

#ifdef _WIN32
  #include "display_scale_win.h"
  #include "displays_win.h"
  #include "virtual_display.h"
  #include "virtual_display_win.h"

  #include <QFile>
  #include <QJsonArray>
  #include <QJsonDocument>
  #include <QJsonObject>
  #include <QSaveFile>
#endif
#ifdef __APPLE__
  #include "display_scale_mac.h"
  #include "meridiandesk_host_mac.h"

  #include <csignal>
#endif

namespace meridiandesk::host {

  namespace pb = meridiandesk::hostctl::v1;
  using namespace std::chrono_literals;

  namespace {

    // 指令流断开后多久重连。组网服务重启要几秒，1 秒重试一次足够快，也不会刷屏。
    constexpr auto resubscribe_delay = 1s;
    // 多久重新列一次显示器（插拔、改分辨率、改缩放后控制端的显示器面板要跟上）。
    // Win 上没人推流时每次要试一遍桌面复制，几十毫秒，10 秒一次不显眼；推流中只查清单，不碰桌面复制
    constexpr auto displays_poll = 10s;
    // Win 会话中多久看一次还有没有屏幕（R-048）：控制着的时候有人关了显示器，几秒内要换到虚拟显示器上；又打开了，几秒内换回来
    constexpr auto no_display_poll = 2s;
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
      QObject *scale_ctx = nullptr;  // 改缩放的线程：系统改一次可能要好几秒，不能堵住指令流
      std::unique_ptr<scale_session_t> scale;  // 改过哪些屏幕、什么时候改回；只在 scale_ctx 的线程里用
      std::mutex displays_mu;  // reported、numbered 在内部线程里写，capture_position 在 Sunshine 的 HTTP 线程里读；uncapturable 几个线程都用
      std::vector<display_t> reported;  // 上次组网服务收下的显示器列表
      // 编号 i+1 是哪块屏幕（采集名）。会话中只往后加，拔掉的也占着号：重排的话，组网服务和控制端记着的“正在看第 2 块”就指到
      // 别的屏幕上，改缩放会改错。没有会话时，清单一变就从 1 重排
      std::vector<std::string> numbered;
      std::atomic<bool> in_session {false};  // 从放行开流（或已经在推流）到会话真正结束，中间断网、换画质也算
      std::vector<std::string> uncapturable;  // 接着、但上次列时采不了的显示器（Win）：推流中自己列清单时要跳过，编号才和采集位置对得上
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
    void report_displays();

#ifdef _WIN32
    /// 一块屏幕都没有时用的虚拟显示器（R-048）。
    virtual_display_t &virtual_display() {
      static auto *v = new virtual_display_t({  // 不析构，理由同 st()；进程没了 Windows 会自己撤掉那块屏幕
        .no_display = win::no_active_display,
        .real_display = win::real_display_active,
        .plug = [] {
          const bool ok = win::plug_virtual_display(log);
          // 马上重报显示器清单：控制端的显示器面板、开流选哪块屏幕都按它，不能还是消失了的那块
          QMetaObject::invokeMethod(st().ctx, [] { report_displays(); }, Qt::QueuedConnection);
          return ok;
        },
        .unplug = win::unplug_virtual_display,
        .pause = [](std::chrono::milliseconds d) { std::this_thread::sleep_for(d); },
        .log = log,
      });
      return *v;
    }
#endif

    /// 会话真正结束：改过的缩放改回去，临时加的虚拟显示器撤掉。
    void session_over();

    /// 一档缩放写进日志的样子。
    std::string describe(const scale_step_t &step) {
      return step.percent ? std::to_string(step.percent) + "%" : std::to_string(step.looks_like_width) + "×" + std::to_string(step.looks_like_height);
    }

    /// 系统存的数写进日志的样子。Win 不在这里换成百分比：改完紧接着的那行“已回报显示器”就有。
    std::string describe(const scale_value_t &value) {
      return value.looks_like_width ? describe(scale_step_t {0, value.looks_like_width, value.looks_like_height}) : std::format("推荐 {:+} 格", value.relative);
    }

#ifdef _WIN32
    /// 列一次显示器并补上分辨率、主显示器。推流中 Sunshine 不能列（见 list_displays），改用“接在桌面上的”减去上次列时采不了的：
    /// 开流前显示器常常睡着，那时的清单是空的，开流叫醒以后才有屏幕，等会话结束再报就晚了。
    std::vector<display_t> list_windows_displays() {
      auto &s = st();
      auto capturable = s.cb.list_displays();
      const auto attached = win::attached_displays();
      std::vector<display_t> out;
      {
        std::lock_guard lock(s.displays_mu);
        if (capturable) {
          out = std::move(*capturable);
          // 一块都采不了时不记：那是此刻采不了（锁屏、别的程序占着桌面复制），不是屏幕的事。记下来的话，紧接着开流，
          // 推流中列出来的就一直是空的，整次会话没有显示器面板，也调不了缩放（R-044）
          if (!out.empty()) {
            s.uncapturable.clear();
            for (const auto &name : attached) {
              if (std::none_of(out.begin(), out.end(), [&](const display_t &d) { return d.name == name; })) {
                s.uncapturable.push_back(name);
              }
            }
          }
        } else {
          s.in_session = true;
          for (const auto &name : attached) {
            if (std::find(s.uncapturable.begin(), s.uncapturable.end(), name) == s.uncapturable.end()) {
              out.push_back({.name = name});
            }
          }
        }
      }
      for (const auto &source : win::active_sources()) {
        for (auto &d : out) {
          if (d.name == source.name) {
            d.primary = source.primary;
            d.width = source.width;
            d.height = source.height;
          }
        }
      }
      return out;
    }
#endif

    /// 此刻的显示器清单，带上各自的缩放。任意线程都能调。
    std::vector<display_t> list_displays() {
      std::vector<display_t> list;
#ifdef _WIN32
      // 在一个新开的线程里列，不在 Qt 的线程里列：Sunshine 列显示器前先把线程切到当前输入桌面（SetThreadDesktop），
      // 而 Qt 的事件循环在本线程建了隐藏窗口，Windows 不许带窗口的线程切桌面（0xAA ERROR_BUSY）。结果是日志每 10 秒一行
      // “Failed to sync desktop to thread”（2026-12-13 公司电脑的 0.1.40 日志），锁屏、UAC 时列的也可能不是用户看到的那张桌面。
      // 新线程没有窗口，切得过去；10 秒一次，开线程的开销可以忽略。
      std::thread([&list] { list = list_windows_displays(); }).join();
#else
      list = st().cb.list_displays().value_or(std::vector<display_t> {});
#endif
      for (auto &d : list) {
        d.scale = read_scale(d.name);
      }
      return list;
    }

    pb::DisplayScale to_message(const scale_step_t &step) {
      pb::DisplayScale m;
      m.setPercent(step.percent);
      m.setLooksLikeWidth(step.looks_like_width);
      m.setLooksLikeHeight(step.looks_like_height);
      return m;
    }

    pb::Display to_message(const display_t &d, quint32 index) {
      pb::Display m;
      m.setIndex(index);
      m.setPrimary(d.primary);
      m.setWidth(d.width);
      m.setHeight(d.height);
      if (d.scale) {
        m.setScale(to_message(d.scale->current));
        m.setRecommendedScale(to_message(d.scale->recommended));
        QList<pb::DisplayScale> steps;
        for (const auto &step : d.scale->steps) {
          steps.append(to_message(step));
        }
        m.setScaleSteps(steps);
      }
      return m;
    }

    /// 这块屏幕的编号，没有就排到最后。从 1 起：0 在 hostctl 里表示“主显示器”。调用前锁好 displays_mu。
    quint32 number_of(const std::string &name) {
      auto &all = st().numbered;
      auto it = std::find(all.begin(), all.end(), name);
      if (it == all.end()) {
        it = all.insert(it, name);
      }
      return static_cast<quint32>(it - all.begin()) + 1;
    }

    /// 列一次显示器，和上次报的不一样（或这次订阅后还没报过）就报给组网服务（hostctl.ReportDisplays）。在内部线程里调用。
    void report_displays() {
      auto &s = st();
      if (!s.cb.list_displays || !s.subscribed) {
        return;
      }
      const auto list = list_displays();
      pb::Displays msg;
      QList<pb::Display> out;
      {
        std::lock_guard lock(s.displays_mu);
        if (s.reported_ok && list == s.reported) {
          return;
        }
        if (!s.in_session) {
          s.numbered.clear();
        }
        for (const auto &d : list) {
          out.append(to_message(d, number_of(d.name)));
        }
      }
      msg.setDisplays(out);
      when_done(s.client->ReportDisplays(msg), [list](QGrpcCallReply *, const QGrpcStatus &status) {
        if (!status.isOk()) {
          return;  // 下次再报
        }
        auto &s = st();
        std::lock_guard lock(s.displays_mu);
        s.reported = list;
        s.reported_ok = true;
        std::string line = "已回报显示器 " + std::to_string(list.size()) + " 块";
        for (size_t i = 0; i < list.size(); ++i) {
          const auto &d = list[i];
          line += (i == 0 ? "：" : "；") + std::to_string(number_of(d.name)) + (d.primary ? "（主）" : "") + " " + std::to_string(d.width) + "×" + std::to_string(d.height) + " 缩放 " + (d.scale ? describe(d.scale->current) : "读不出");
        }
        log(line);
      });
    }

#ifdef _WIN32
    /// 存盘认屏幕用的编号：登录的人 + 显示器；没人登录时为空。为什么带上人：Win 的缩放是各人各存一份，会话中甲注销、
    /// 乙登录，拿乙的缩放来比只会当成“电脑前的人改过”，把甲欠着的那笔划掉。带上以后乙在的时候认不出这块屏幕，等甲回来再还。
    std::string saved_id(const win::source_t &source) {
      const auto user = win::session_user();
      return user.empty() ? "" : user + "|" + source.monitor;
    }

    /// 还没改回去的缩放记在这里（见 callbacks_t::data_dir）。Mac 不用：那边的改法进程没了系统自己还原。
    QString scale_file() {
      return QString::fromStdString(st().cb.data_dir) + "/display-scale.json";
    }

    std::vector<scale_change_t> load_scale_changes() {
      std::vector<scale_change_t> out;
      QFile f(scale_file());
      if (!f.open(QIODevice::ReadOnly)) {
        return out;  // 平时就没有这个文件
      }
      for (const auto &v : QJsonDocument::fromJson(f.readAll()).array()) {
        const auto o = v.toObject();
        const auto monitor = o["monitor"].toString().toStdString();
        if (o.contains("ours_step")) {
          out.push_back({monitor, {.relative = o["original_step"].toInt()}, {.relative = o["ours_step"].toInt()}});
          continue;
        }
        // 0.1.50 早先的测试包写的是百分比，也没记是谁：按现在的分辨率、现在登录的人换算一次，屏幕不在就算了
        for (const auto &source : win::active_sources()) {
          const auto original = find_scale_value(source.name, {.percent = static_cast<unsigned>(o["original"].toInt())});
          const auto ours = find_scale_value(source.name, {.percent = static_cast<unsigned>(o["ours"].toInt())});
          if (const auto id = saved_id(source); source.monitor == monitor && !id.empty() && original && ours) {
            out.push_back({id, *original, *ours});
          }
        }
      }
      return out;
    }

    bool save_scale_changes(const std::vector<scale_change_t> &changes) {
      if (changes.empty()) {
        QFile f(scale_file());
        return !f.exists() || f.remove();
      }
      QJsonArray list;
      for (const auto &c : changes) {
        list.append(QJsonObject {{"monitor", QString::fromStdString(c.monitor)}, {"original_step", c.original.relative}, {"ours_step", c.ours.relative}});
      }
      QSaveFile f(scale_file());  // 写到旁边、刷到磁盘再换名：断电也不会留下半个文件
      return f.open(QIODevice::WriteOnly) && f.write(QJsonDocument(list).toJson()) >= 0 && f.commit();
    }
#endif

    /// 采集名换成存盘用的屏幕编号；屏幕不在、没人登录时为空。Mac 不落盘，采集名就能认。
    std::string monitor_of(const std::string &name) {
#ifdef _WIN32
      for (const auto &s : win::active_sources()) {
        if (s.name == name) {
          return saved_id(s);
        }
      }
      return {};
#else
      return name;
#endif
    }

    /// monitor_of 反过来；屏幕不在、登录的不是那个人时为空。
    std::string name_of(const std::string &monitor) {
#ifdef _WIN32
      for (const auto &s : win::active_sources()) {
        if (saved_id(s) == monitor) {
          return s.name;
        }
      }
      return {};
#else
      return monitor;
#endif
    }

    scale_io_t scale_io() {
      return {
        .read = [](const std::string &monitor) { return read_scale_value(name_of(monitor)); },
        .set = [](const std::string &monitor, const scale_value_t &value) {
          static std::string last_failure;  // 改不回去时每 10 秒重试一次，同一个原因只记一行
          const auto name = name_of(monitor);
          const bool ok = set_scale(name, value);
          std::string line = "显示缩放：" + name + (ok ? " 改成 " : " 没能改成 ") + describe(value);
#ifdef _WIN32
          line += ok ? "" : "，" + win::scale_failure();
#elif defined(__APPLE__)
          line += ok ? "" : "，" + mac::scale_failure();
#endif
          if (ok || line != last_failure) {
            log(line);
          }
          last_failure = ok ? "" : line;
          return ok;
        },
#ifdef _WIN32
        .save = [](const std::vector<scale_change_t> &changes) {
          const bool ok = save_scale_changes(changes);
          if (!ok) {
            log("显示缩放：没能记下原来是哪档，这次不改");
          }
          return ok;
        },
#else
        .save = [](const std::vector<scale_change_t> &) { return true; },
#endif
      };
    }

    /// 到改缩放的线程里排队做 f。同一个线程按先后做：会话结束时的“改回去”不会赶在还没做完的“改成”前面。
    void on_scale_thread(std::function<void(scale_session_t &)> f) {
      QMetaObject::invokeMethod(st().scale_ctx, [f = std::move(f)] { f(*st().scale); }, Qt::QueuedConnection);
    }

    /// 把会话中改过的缩放改回去。when 是 &scale_session_t::end（会话真正结束）或 &scale_session_t::retry（上次没改成的再试）。
    void restore_scale(int (scale_session_t::*when)()) {
      on_scale_thread([when](scale_session_t &scale) {
        if (const int n = (scale.*when)(); n > 0) {
          log("显示缩放：会话前的样子已恢复，" + std::to_string(n) + " 块屏幕");
          QMetaObject::invokeMethod(st().ctx, [] { report_displays(); }, Qt::QueuedConnection);
        }
      });
    }

    /// 执行 HostCommand.set_display_scale（R-044）：改、读回真实的样子、回报。成败都回报，组网服务那头有人等着。
    void set_display_scale(const pb::SetDisplayScale &m) {
      auto &s = st();
      std::string name;
      if (const auto pos = capture_position(m.displayIndex())) {
        std::lock_guard lock(s.displays_mu);
        name = s.reported[*pos].name;
      }
      const scale_step_t step {m.scale().percent(), m.scale().looksLikeWidth(), m.scale().looksLikeHeight()};
      on_scale_thread([name, step, id = m.requestId(), index = m.displayIndex()](scale_session_t &scale) {
        std::string code;
        const auto value = find_scale_value(name, step);
        if (name.empty()) {
          code = "NO_DISPLAY";
        } else if (!value) {
          code = "SCALE_UNSUPPORTED";
        } else if (const auto monitor = monitor_of(name); monitor.empty() || !scale.change(monitor, *value)) {
          code = "SCALE_FAILED";
        }
        pb::DisplayScaleResult result;
        result.setRequestId(id);
        result.setCode(QString::fromStdString(code));
        for (const auto &d : list_displays()) {
          if (d.name == name) {
            result.setDisplay(to_message(d, index));
          }
        }
        QMetaObject::invokeMethod(st().ctx, [result] {
          // 等组网服务收下这块屏幕的结果，再强制整份重报一次。一改完就断开时，改回去可能已经做完：列出来和上次报的一样，
          // 不强制就不会报，对方一直以为还是改过的那档；两条一起发也不行，服务那头不保证先后，试过 15 次里有 5 次停在改过的那档
          when_done(st().client->DisplayScaleFinished(result), [](QGrpcCallReply *, const QGrpcStatus &) {
            {
              std::lock_guard lock(st().displays_mu);
              st().reported_ok = false;
            }
            report_displays();
          });
        }, Qt::QueuedConnection);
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

    void session_over() {
      st().in_session = false;
      restore_scale(&scale_session_t::end);
#ifdef _WIN32
      // 排在改回缩放后面、同一个线程里：先撤的话那块屏幕的缩放就没处改了；撤一次要一两秒，也不能堵住指令流。
      // 刚结束又马上重连的，新会话还在用这块，不撤
      on_scale_thread([](scale_session_t &) {
        if (!st().in_session) {
          virtual_display().end();
        }
      });
#endif
    }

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
        session_over();  // 会话跟着没了，也没人会再发 kick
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
          // 会话真正结束时组网服务总会发这条；中途断网、换画质只是推流断一下，不发，缩放就不来回跳
          session_over();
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
        } else if (m->hasSetDisplayScale()) {
          set_display_scale(m->setDisplayScale());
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
#ifdef _WIN32
        s.scale = std::make_unique<scale_session_t>(scale_io(), load_scale_changes());
#else
        s.scale = std::make_unique<scale_session_t>(scale_io(), std::vector<scale_change_t> {});
#endif
        auto *scale_thread = new QThread;
        s.scale_ctx = new QObject;
        s.scale_ctx->moveToThread(scale_thread);
        scale_thread->start();
        restore_scale(&scale_session_t::retry);  // 上次没来得及改回的（推流进程被杀、断电）
        subscribe();
        auto *poll = new QTimer(s.ctx);
        QObject::connect(poll, &QTimer::timeout, s.ctx, [] {
          report_displays();
          restore_scale(&scale_session_t::retry);  // 会话结束时显示器睡着了的，醒来补上
        });
        poll->start(displays_poll);
#ifdef _WIN32
        auto *no_display = new QTimer(s.ctx);
        QObject::connect(no_display, &QTimer::timeout, s.ctx, [] {
          if (st().in_session && win::no_active_display()) {
            on_scale_thread([](scale_session_t &) { virtual_display().ensure([] { return st().in_session.load(); }); });
          } else if (st().in_session) {
            // 真显示器打开了就撤掉虚拟的。正在截的那块没了，Sunshine 自己重新列屏幕、换到还在的那块，会话不断
            on_scale_thread([](scale_session_t &) {
              if (virtual_display().watch(std::chrono::steady_clock::now())) {
                QMetaObject::invokeMethod(st().ctx, [] { report_displays(); }, Qt::QueuedConnection);
              }
            });
          }
        });
        no_display->start(no_display_poll);
#endif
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
      virtual_display().ensure([] { return st().in_session.load(); });  // 叫不醒：显示器已经不在系统里了（R-048）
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
    if (r && r->allowed) {
      st().in_session = true;
      if (is_launch) {
        wake_display();
      }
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
    if (display_index > s.numbered.size()) {
      return std::nullopt;
    }
    const auto &name = s.numbered[display_index - 1];
    const auto it = std::find_if(s.reported.begin(), s.reported.end(), [&](const display_t &d) { return d.name == name; });
    return it == s.reported.end() ? std::nullopt : std::optional(static_cast<int>(it - s.reported.begin()));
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
