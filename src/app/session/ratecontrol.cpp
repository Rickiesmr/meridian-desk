// 自动码率规则的实现（ratecontrol.h，R-045）。数字在 tools/dev/ratecontrol_test.cpp 的模拟线路上调过：限速器按实测拟合，
// 零星丢包用同一条线路上录下来的（evidence/smooth-scale-1222/plan.md）。
#include "ratecontrol.h"

#include <algorithm>
#include <utility>

namespace meridiandesk {

  namespace {
    // 冗余 20%：六包里丢一包还补得回来，丢不到 8% 的看不出来，不降。跨网、信号弱的线路常年丢百分之二三，
    // 那种降了照样丢，只会变糊
    constexpr double kBigLoss = 0.08, kRepairable = 1.0 / 6;
    // 要连着三拍（150～200 毫秒）：录到的零星丢包 35 阵里 32 阵不到三拍。改一次就顿一下、一分钟才许升一次的编码器要五拍：
    // 冤枉一刀太贵，三拍的话录到的那种线路上几分钟就沉到十几兆，还顿二十几下
    constexpr int kStreakTicks = 3, kStutterStreakTicks = 5;
    // 几拍的丢包说明不了线路真有这么窄，连着几阵也只当它有 8 Mbps；一秒里大半时间在丢，才信它更窄
    constexpr double kStreakLineKbps = 8000;
    // 中间夹着几拍没丢的（一帧大一帧小的内容）：一秒里平均丢这么多、一半以上的拍在丢，也算
    constexpr double kOftenShare = 0.5;
    constexpr std::int64_t kSecondMs = 1000, kSecondBusyMs = 500;
    // 一拍发的量到目标的四分之一才算“正在大量发”：桌面不动时一帧就几个包，点开窗口也只有一帧大的（摊在一拍里是目标的三分之一）
    constexpr double kBusyShare = 0.25;
    // 看一秒的平均时，发到 4 Mbps 也算：线路只有几兆、目标还在几十兆时，窗口里放个视频到不了四分之一，每帧都坏也看不见
    constexpr double kBusyKbps = 4000;
    // 送到的量要除以“发了目标的几成”才是线路的宽度：30 帧的电影只用一半的目标，照送到的量降，一刀就从 80 降到 36，
    // 下一刀再砍一半。八成以上算用满：量的这一两拍里总有一点空当
    constexpr double kFullSent = 0.8;

    // 一秒里排队长了 15 毫秒以上，再等就要丢了。换到更远的路是一下子跳上去的，长的一多半在同一拍
    constexpr int kQueueGrowMs = 15;
    // 这一秒里大量发够 0.3 秒才看排队：桌面几乎不动时排队变长是别人的流量或者 Wi-Fi，量到的速率也说明不了线路
    // （原来一降就到底，再动起来要 40 秒才清楚）
    constexpr std::int64_t kQueueBusyMs = 300;
    constexpr std::size_t kRisingTicks = 3;

    // 降完：命令在路上、编码器换挡、旧包还在路上，400 毫秒里看到的还是旧码率的丢包
    constexpr std::int64_t kQuietMs = 400;
    // 降到真送到的九成：剩一成让限速器把突发额度攒回来
    constexpr double kKeep = 0.9;
    // 不知道线路上限时：用满 1.5 秒没出事就升三成。按“用满”计时不按钟表：办公时动两秒停五秒，停的时候说明不了线路
    constexpr double kProofMs = 1500;
    constexpr double kFullShare = 0.6;
    // 用掉一成半到六成的，时间按五分之一算：Mac 的编码器编 4K 时，给 20 Mbps 只用 4，一点不算的话线路抖一下降到 20 就永远升不回来
    constexpr double kPartShare = 0.15, kPartWeight = 0.2;
    constexpr double kFreshStep = 1.3;

    // 知道上限时：在九成上待着，隔一阵试一次超过它一成半。超这么多，冗余正好全补得回来，试不成也看不出卡；
    // 每次试不成下次就隔两倍久。第一次只隔一秒：多半是冤枉的那一刀，早点翻案早点清楚。最多隔一分钟：
    // 晚高峰过去以后几分钟内要回得来
    constexpr double kProbe = 1.15;
    constexpr std::int64_t kFirstWaitMs = 1000, kSecondWaitMs = 5000, kMaxWaitMs = 60'000;
    // 动一阵停一阵、放 30 帧的电影时，额度总是满的，下面那本账算不出结果：试着的码率用满十秒没出事就认了，接着再试高一点
    constexpr double kAcceptMs = 10'000, kFullCredit = 0.9;
    // 改一次就顿一下的编码器（Intel、AMD、软件编码：重建要 50～80 毫秒再加一个关键帧）：往上改至少隔一分钟，试不成的话最多隔五分钟
    constexpr std::int64_t kStutterWaitMs = 60'000, kStutterMaxWaitMs = 300'000;
    // 限速器没用完的额度会攒起来（量到 49 Mbps 的线路约 8 MB，合 1.3 秒的量），所以超过上限也先不丢。攒了多少按 m_lineKbps 算得出来，
    // 花光了再多花 0.2 秒的量还没丢，就是 m_lineKbps 量低了。量它本身有误差，超过 2% 的才算超
    constexpr double kBurstMs = 2000, kMarginMs = 200, kLineError = 1.02;

    // 任何一段时间里送到的，减去额度的上限（量到 8～9 MB），剩下的都是线路自己送的，这就证明了线路至少有多宽。
    // 降完 0.6 秒都干净，就直接回到证明过的码率；从降算起用满 6 秒之内又丢，说明线路真的变窄了，以前的证明作废。
    // 按用满计时不按钟表：办公时动两秒停五秒，停的时候就把钟表上的几秒耗完了，每 14 秒就又回去丢一次
    constexpr double kBurstBytes = 9e6;
    constexpr std::int64_t kHistoryMs = 30'000, kHistoryStepMs = 250;
    constexpr double kCleanMs = 600;
    constexpr double kTrialMs = 6000;

    // 降了以后丢的还有原来的七成以上：不是码率太高，是线路就这样丢（信号弱的 Wi-Fi、手机热点）。回到降之前的码率，
    // 以后丢得补不回来（六分之一）才降。不然丢 7% 的线路会一刀一刀降到底，画面糊成一片，其实冗余全补得回来
    constexpr double kSameLoss = 0.7, kLooser = 1.5;
    constexpr std::int64_t kCompareMs = 30'000;

    constexpr double kStableMs = 10'000;  // 用满这么久没降过，才算稳
  }  // namespace

  RateControl::Limits RateControl::Limits::startingAt(int ceilingKbps, int fps, Stable remembered, bool changeStutters) {
    // 没见过的电脑从 40 Mbps 起：公网上量到的线路能长期跑 49，好线路上从 40 升到 80 只要 5 秒。
    // 改一次顿一下的不这样：好线路上白顿三四下，不如直接用谈好的，装不下时降一次
    int start = changeStutters ? ceilingKbps : 40'000;
    if (remembered.kbps > 0) {
      start = remembered.isLimit ? remembered.kbps : std::max(remembered.kbps, start);
    }
    // 降到底也留 2 Mbps：再低画面糊得没法用，不如让它丢
    return {ceilingKbps, std::min(start, ceilingKbps), std::min(2000, ceilingKbps), fps, remembered.isLimit && remembered.kbps < ceilingKbps,
            changeStutters};
  }

  RateControl::RateControl(Limits limits):
      m_limits(limits),
      m_target(std::clamp(limits.startKbps, limits.floorKbps, limits.ceilingKbps)),
      m_lineKbps(limits.startIsLimit ? m_target : 0),
      m_creditBytes(m_lineKbps * kBurstMs / 8),  // 开流前没怎么发，额度是满的
      m_waitMs(kSecondWaitMs),
      m_bigLoss(kBigLoss) {}

  void RateControl::Busy::add(const Busy &tick) {
    ms += tick.ms;
    ticks += tick.ticks;
    lossyTicks += tick.lossyTicks;
    packets += tick.packets;
    received += tick.received;
    bytes += tick.bytes;
  }

  RateControl::Busy RateControl::tick(std::size_t i) const {
    const Tick &from = m_samples[i - 1], &to = m_samples[i];
    Busy b;
    b.received = to.received - from.received;
    b.packets = std::max(to.expected - from.expected, b.received);
    b.bytes = to.bytes - from.bytes;
    b.ms = to.ms - from.ms;
    b.lossyTicks = b.loss() >= m_bigLoss;
    b.ticks = b.ms > 0 && b.received > 0 && b.sentKbps() >= std::min(kBusyShare * m_target, kBusyKbps);
    return b;
  }

  RateControl::Busy RateControl::lastSecond() const {
    Busy sum;
    for (std::size_t i = 1; i < m_samples.size(); ++i) {
      if (const Busy b = tick(i); b.ticks > 0) {
        sum.add(b);
      }
    }
    return sum;
  }

  RateControl::Busy RateControl::losingStreak(int atMost) const {
    Busy sum;
    for (std::size_t i = m_samples.size() - 1; i > 0 && sum.ticks < atMost; --i) {
      const Busy b = tick(i);
      // 这里要发够目标的四分之一，4 Mbps 不算数：那时一拍只有几十个包，平均丢 3%～5% 也会碰巧连着三拍过 8%，而且送到的量折算
      // 出来的线路偏窄，一刀从 40 砍到 20，几分钟回不来。线路真的只有几兆时，一秒里大半的拍都在丢，由 cutIfLosing 的“大半在丢”接住
      if (b.ticks == 0 || b.sentKbps() < kBusyShare * m_target || b.loss() < m_bigLoss) {
        break;
      }
      sum.add(b);
    }
    return sum;
  }

  double RateControl::queueGrowth() const {
    const std::size_t last = m_samples.size() - 1;
    if (last < kRisingTicks) {
      return 0;
    }
    int shortest = m_samples[last].queueDelayMs, biggestStep = 0;
    std::int64_t since = m_samples[last].ms;
    for (std::size_t i = last; i > 0; --i) {
      const int before = m_samples[i - 1].queueDelayMs, step = m_samples[i].queueDelayMs - before;
      if (before < 0 || (last - i < kRisingTicks && step <= 0)) {
        return 0;
      }
      if (before < shortest) {
        shortest = before;
        since = m_samples[i - 1].ms;
      }
      biggestStep = std::max(biggestStep, step);
    }
    const int grown = m_samples[last].queueDelayMs - shortest;
    return grown >= kQueueGrowMs && biggestStep <= grown / 2 ? double(grown) / (m_samples[last].ms - since) : 0;
  }

  void RateControl::learn() {
    const Tick &now = m_samples.back();
    if (!m_history.empty() && now.ms - m_history.back().ms < kHistoryStepMs) {
      return;
    }
    for (const Tick &from : m_history) {
      m_carriedKbps = std::max(m_carriedKbps, (double(now.bytes - from.bytes) - kBurstBytes) * 8 / (now.ms - from.ms));
    }
    m_history.push_back(now);
    while (m_history.front().ms < now.ms - kHistoryMs) {
      m_history.pop_front();
    }
  }

  int RateControl::change(std::int64_t nowMs, int kbps) {
    m_target = kbps;
    m_provenMs = 0;
    m_changedAt = nowMs;
    return m_target;
  }

  double RateControl::perSent(double sentKbps) const {
    return sentKbps > m_target ? m_target / sentKbps : 1;
  }

  double RateControl::lineWidth(double receivedKbps, double sentKbps) const {
    return receivedKbps / (sentKbps < kFullSent * m_target ? std::max(kBusyShare, sentKbps / m_target) : 1);
  }

  bool RateControl::cuttingIsNoUse(std::int64_t nowMs, double loss) {
    // 正在试着超过上限时丢，就是试出来的
    const bool lowered = !m_probing && m_target < m_cutFrom && nowMs - m_changedAt < kCompareMs;
    return std::exchange(m_cutLoss, loss) * kSameLoss <= loss && lowered && loss < kRepairable;
  }

  int RateControl::cut(std::int64_t nowMs, double lineKbps, double sentKbps) {
    m_cutFrom = m_target;
    m_bigLoss = kBigLoss;  // 放宽只管到又一次真的降：又有上限又丢包的线路上一直放宽，每次撞上限都多坏好几帧
    if (std::exchange(m_probing, false)) {
      m_waitMs = std::clamp(m_waitMs * 2, kSecondWaitMs, m_limits.changeStutters ? kStutterMaxWaitMs : kMaxWaitMs);
    } else {
      m_waitMs = kFirstWaitMs;
    }
    m_backTo = 0;
    m_onTrial = false;
    m_lineKbps = lineKbps;
    m_creditBytes = 0;
    m_uncutMs = 0;
    m_quietUntil = nowMs + kQuietMs;
    return change(nowMs, std::max(m_limits.floorKbps, static_cast<int>(kKeep * lineKbps * perSent(sentKbps))));
  }

  int RateControl::cutIfLosing(std::int64_t nowMs, const Busy &second) {
    if (m_target <= m_limits.floorKbps) {
      return 0;
    }
    const int needed = m_limits.changeStutters ? kStutterStreakTicks : kStreakTicks;
    const bool streak = losingStreak(needed).ticks >= needed;
    const double narrowest = m_lineKbps > 0 ? std::min(m_lineKbps, kStreakLineKbps) : kStreakLineKbps;
    const Busy latest = losingStreak(needed - 1);  // 第一拍可能丢到一半才开始，不算它
    const bool narrow = streak && m_target > narrowest;
    const bool often = second.ms >= kSecondBusyMs && second.loss() >= m_bigLoss && second.lossyTicks >= kOftenShare * second.ticks;
    if (narrow || often) {
      const Busy &seen = narrow ? latest : second;
      if (cuttingIsNoUse(nowMs, seen.loss())) {
        m_bigLoss = std::min(kRepairable, kLooser * seen.loss());
        m_lineKbps = m_backTo = 0;
        m_quietUntil = nowMs + kQuietMs;
        return change(nowMs, m_cutFrom);
      }
    }
    if (narrow) {
      if (m_backTo > 0 || (m_onTrial && m_uncutMs < kTrialMs)) {
        m_carriedKbps = 0;
        m_history.clear();
      }
      const int back = std::min<double>(m_target, lineWidth(m_carriedKbps, latest.sentKbps()));
      const int kbps = cut(nowMs, std::max(narrowest, lineWidth(latest.receivedKbps(), latest.sentKbps())), latest.sentKbps());
      m_backTo = back;
      return kbps;
    }
    if (often) {
      return cut(nowMs, lineWidth(second.receivedKbps(), second.sentKbps()), second.sentKbps());
    }
    if (const double growth = second.ms >= kQueueBusyMs ? queueGrowth() : 0; growth > 0) {
      const double sent = second.sentKbps() * (1 + growth);  // 送到的加上排在路上的
      return cut(nowMs, lineWidth(second.receivedKbps(), sent), sent);
    }
    return 0;
  }

  int RateControl::raise(std::int64_t nowMs, double sentKbps) {
    if (m_limits.changeStutters && nowMs - m_changedAt < kStutterWaitMs) {
      return 0;
    }
    double next = m_target * kFreshStep;
    if (m_lineKbps > 0) {
      const double line = m_lineKbps * perSent(sentKbps);
      if (m_target < 0.97 * kKeep * line) {
        next = std::min(next, kKeep * line);  // 离上限还远（刚才降过了头）：直接回到九成
      } else if (nowMs - m_changedAt >= m_waitMs) {
        next = kProbe * line;
        m_probing = true;
      } else {
        return 0;
      }
    }
    const int kbps = std::min(m_limits.ceilingKbps, static_cast<int>(next));
    return kbps > m_target ? change(nowMs, kbps) : 0;
  }

  int RateControl::onTick(const Tick &now) {
    if (now.ms < m_quietUntil) {
      m_samples.clear();
    }
    m_samples.push_back(now);
    learn();
    while (m_samples.front().ms < now.ms - kSecondMs) {
      m_samples.pop_front();
    }
    if (m_samples.size() < 2) {
      return 0;
    }

    const Busy second = lastSecond();
    if (const int kbps = cutIfLosing(now.ms, second)) {
      return kbps;
    }

    const Tick &before = m_samples[m_samples.size() - 2];
    const double ms = double(std::max<std::int64_t>(1, now.ms - before.ms)), bits = double(now.bytes - before.bytes) * 8;
    if (m_lineKbps > 0) {
      m_creditBytes = std::min(m_creditBytes + (kLineError * m_lineKbps * ms - bits) / 8, m_lineKbps * kBurstMs / 8);
      if (m_creditBytes < -m_lineKbps * kMarginMs / 8) {
        m_lineKbps = 0;
        m_probing = false;
      }
    }
    // 用没用满按每帧看，不按时间看：编码器一帧最多用一帧的份额，放 30 帧的电影时一秒只发得出目标的一半，
    // 按时间看就永远升不上去
    double framesMs = std::min(ms, (now.frames - before.frames) * 1000.0 / m_limits.fps);
    if (framesMs <= 0 || bits < kPartShare * m_target * framesMs) {
      return 0;
    }
    if (bits < kFullShare * m_target * framesMs) {
      framesMs *= kPartWeight;
    }
    if (second.loss() >= m_bigLoss) {  // 已经降到底了还在大丢：不算用满没出事
      m_provenMs = m_uncutMs = 0;
      return 0;
    }
    m_provenMs += framesMs;
    m_uncutMs += framesMs;
    if (m_uncutMs >= kStableMs) {
      // 正在试着超过上限的那一段可能靠额度撑着，不算
      m_stable = {m_lineKbps > 0 ? std::min(m_target, static_cast<int>(m_lineKbps)) : m_target, m_lineKbps > 0 && m_target < m_limits.ceilingKbps};
    }
    if (m_backTo > 0 && m_provenMs >= kCleanMs) {
      const int back = std::exchange(m_backTo, 0);
      if (back > m_target) {
        m_lineKbps = std::max(m_lineKbps, m_carriedKbps);
        m_onTrial = true;
        return change(now.ms, back);
      }
    }
    if (m_probing && m_provenMs >= kAcceptMs && m_creditBytes >= kFullCredit * m_lineKbps * kBurstMs / 8) {
      m_probing = false;
      m_lineKbps = m_target / perSent(second.sentKbps());
      m_waitMs = kFirstWaitMs;
    }
    return m_provenMs >= (m_lineKbps > 0 ? kCleanMs : kProofMs) ? raise(now.ms, second.sentKbps()) : 0;
  }

}  // namespace meridiandesk
