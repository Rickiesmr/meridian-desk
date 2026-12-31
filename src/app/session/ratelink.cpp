// ratelink.h 的实现（R-045）：三条线程之间怎么走。收包线程只把一拍的数转交过来；moonlight 的“连上了、结束了”也排到
// 本线程；算完码率在本线程发给被控端（最多等十几毫秒）。主线程只读一个原子数。
#include "ratelink.h"

#include "Limelight.h"
#include "meridiandesk_common.h"
#include "ratecontrol.h"
#include "streaming/session.h"
#include "streaming/video/ffmpeg-renderers/pacer/framestats.h"

#include <QDateTime>
#include <QDebug>
#include <QSettings>
#include <algorithm>
#include <optional>
#include <vector>

namespace meridiandesk::app {

  namespace {
    constexpr std::uint64_t kLogEveryUs = 10'000'000;
    // 线路会变（换宽带、换地方），一个月前量的不算数
    constexpr int kRememberDays = 30;
    constexpr int kBackgroundKbps = 1500;  // 没在看的那台（specs/006 R-604）：够它一直有完整画面，切回来不用等

    /// 日志一行要的累计数，前后两次相减
    struct Counters {
      MD_VIDEO_TICK tick {};
      unsigned long long drawn = 0, dropped = 0, repeats = 0;

      static Counters now(const MD_VIDEO_TICK &tick) {
        const auto &s = framepacing::g_Stats;
        return {tick, s.rendered, s.dropped, s.repeats};
      }
    };

    /// 排好序以后第 p 位
    int percentile(std::vector<int> &sorted, double p) {
      return sorted.empty() ? -1 : sorted[static_cast<std::size_t>(p * (sorted.size() - 1))];
    }
  }  // namespace

  /// 活在 m_thread 里；除了 received，都只在那个线程上调
  class RateLink::Worker: public QObject {
  public:
    explicit Worker(RateLink *link):
        m_link(link) {}

    void start(const QString &hostId, int ceilingKbps, int fps) {
      m_hostId = hostId;
      m_ceiling = ceilingKbps;
      m_control.reset();
      m_logged.reset();
      m_delays.clear();
      m_running = true;
      m_fps = fps;
      if (MdHostHasLiveBitrate()) {
        const auto last = remembered();
        const auto limits = RateControl::Limits::startingAt(ceilingKbps, fps, last, MdBitrateChangeStutters());
        m_control.emplace(limits);
        use(m_background ? kBackgroundKbps : limits.startKbps);
        qInfo().nospace() << "meridiandesk: rate start " << limits.startKbps << " of " << ceilingKbps << " kbps"
                          << (last.kbps > 0 ? last.isLimit ? ", remembered line limit" : ", remembered" : "")
                          << (limits.changeStutters ? ", host rebuilds its encoder for every change" : "");
      } else {
        qInfo() << "meridiandesk: rate fixed at" << ceilingKbps << "kbps, host can't change it while streaming";
      }
      MdSetVideoTickCallback(&Worker::received, this);
    }

    void stop() {
      MdSetVideoTickCallback(nullptr, nullptr);
      m_running = false;
      if (!m_control) {
        return;
      }
      // 说明不了线路的什么都不写，日期也不动：以前记的还有效，也不会因为老在用而永远不过期
      if (const auto stable = m_control->stable(); stable.replaces(remembered(), m_ceiling)) {
        remember(stable);
      }
      m_control.reset();
      publish(0);
    }

    void setBackground(bool background) {
      if (background == m_background) {
        return;
      }
      m_background = background;
      if (!m_control) {
        return;
      }
      if (background) {
        use(kBackgroundKbps);
        return;
      }
      // 后台那段收到的包说明不了线路：从离开前的目标重新开始判断，离开前认出的线路上限也留着
      RateControl::Limits limits = RateControl::Limits::startingAt(m_ceiling, m_fps, m_control->stable(), MdBitrateChangeStutters());
      limits.startKbps = m_control->target();
      const auto stable = m_control->stable();
      m_control.emplace(limits);
      if (stable.replaces(remembered(), m_ceiling)) {
        remember(stable);
      }
      use(limits.startKbps);
    }

    /// 收包线程里调（MdVideoTickCallback）：只转交，不耽误它收包
    static void received(const MD_VIDEO_TICK *tick, void *context) {
      auto *self = static_cast<Worker *>(context);
      QMetaObject::invokeMethod(self, [self, t = *tick] { self->onTick(t); }, Qt::QueuedConnection);
    }

  private:
    void onTick(const MD_VIDEO_TICK &t) {
      if (!m_running) {
        return;  // 停之前就排在队里的
      }
      if (m_control && !m_background) {
        const int kbps = m_control->onTick({static_cast<std::int64_t>(t.nowUs / 1000), t.packetsExpected, t.packetsReceived, t.bytesReceived, t.framesSeen, t.queueDelayMs});
        if (kbps > 0) {
          use(kbps);
        }
      }
      if (t.queueDelayMs >= 0) {
        m_delays.push_back(t.queueDelayMs);
      }
      if (!m_logged) {
        m_logged = Counters::now(t);
      } else if (t.nowUs - m_logged->tick.nowUs >= kLogEveryUs) {
        log(Counters::now(t));
      }
    }

    void use(int kbps) {
      MdSendBitrate(static_cast<std::uint32_t>(kbps));
      publish(kbps);
    }

    void publish(int kbps) {
      m_link->m_kbps = kbps;
      QMetaObject::invokeMethod(m_link, &RateLink::changed, Qt::QueuedConnection);
    }

    QString settingsGroup() const {
      return "meridiandesk/rate/" + m_hostId;
    }

    void remember(const RateControl::Stable &stable) const {
      QSettings settings;
      settings.beginGroup(settingsGroup());
      settings.setValue("kbps", stable.kbps);
      settings.setValue("limit", stable.isLimit);
      settings.setValue("date", QDate::currentDate());
    }

    /// 上次在这台电脑上稳在多少；没记过或太久了 kbps 为 0
    RateControl::Stable remembered() const {
      QSettings settings;
      settings.beginGroup(settingsGroup());
      if (settings.value("date").toDate().daysTo(QDate::currentDate()) > kRememberDays) {
        return {};
      }
      return {settings.value("kbps").toInt(), settings.value("limit").toBool()};
    }

    /// 一行说清这 10 秒：该用多少、收到多少、丢多少、坏几帧、排队多久、画了几帧
    void log(const Counters &now) {
      const Counters &before = *m_logged;
      const double seconds = (now.tick.nowUs - before.tick.nowUs) / 1e6;
      const auto packets = now.tick.packetsExpected - before.tick.packetsExpected;
      const auto lost = packets - std::min(packets, now.tick.packetsReceived - before.tick.packetsReceived);
      std::sort(m_delays.begin(), m_delays.end());
      std::uint32_t rtt = 0;
      LiGetEstimatedRttInfo(&rtt, nullptr);
      qInfo().noquote() << QString::asprintf(
        "meridiandesk: rate target %.1f received %.1f Mbps, loss %.2f%%, frames %u broken %u repaired %u, queue p50 %d p95 %d ms, "
        "drawn %llu dropped %llu repeats %llu, display %.1f Hz, rtt %u ms",
        (m_background ? kBackgroundKbps : m_control ? m_control->target() : m_ceiling) / 1000.0,
        (now.tick.bytesReceived - before.tick.bytesReceived) * 8 / seconds / 1e6,
        packets > 0 ? 100.0 * lost / packets : 0.0,
        now.tick.framesSeen - before.tick.framesSeen,
        now.tick.framesBroken - before.tick.framesBroken,
        now.tick.framesRepaired - before.tick.framesRepaired,
        percentile(m_delays, 0.5),
        percentile(m_delays, 0.95),
        now.drawn - before.drawn,
        now.dropped - before.dropped,
        now.repeats - before.repeats,
        framepacing::g_Stats.refreshHz.load(),
        rtt
      );
      m_logged = now;
      m_delays.clear();
    }

    RateLink *const m_link;
    bool m_running = false;
    QString m_hostId;
    int m_ceiling = 0;
    int m_fps = 60;
    bool m_background = false;
    std::optional<RateControl> m_control;  // 空 = 被控端不支持
    std::optional<Counters> m_logged;
    std::vector<int> m_delays;
  };

  RateLink::RateLink(QObject *parent):
      QObject(parent),
      m_worker(new Worker(this)) {
    m_thread.setObjectName("RateLink");
    m_worker->moveToThread(&m_thread);
    m_thread.start();
  }

  RateLink::~RateLink() {
    m_thread.quit();
    m_thread.wait();
    MdSetVideoTickCallback(nullptr, nullptr);  // 等线程停了再取消：它正好在 start 里的话会又登记上
    delete m_worker;
  }

  void RateLink::setBackground(bool background) {
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, background] { worker->setBackground(background); }, Qt::QueuedConnection);
  }

  void RateLink::follow(Session *session, const QString &hostId, int ceilingKbps, int fps) {
    // 两个信号都从 moonlight 自己的线程发，直接排到工作线程，不经主线程
    connect(session, &Session::connectionStarted, m_worker, [worker = m_worker, hostId, ceilingKbps, fps] {
      worker->start(hostId, ceilingKbps, fps);
    });
    connect(session, &Session::sessionFinished, m_worker, [worker = m_worker] {
      worker->stop();
    });
  }

}  // namespace meridiandesk::app
