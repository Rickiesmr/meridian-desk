// 自动码率的判断规则（R-045）：按收包情况定被控端该用多大码率。只有规则，不碰 Qt、网络和时钟，能单独编测试
// （tools/dev/ratecontrol_test.py，在模拟线路上跑）；收包数从哪来、怎么通知被控端见 ratelink.h。
// 为什么要它：2026-12-22 在用户的 Mac 和 PC 之间量过，运营商对公网 IPv6 限速，画面一大动 80 Mbps 就丢三分之一的包，
// 冗余只补得回六分之一，成片丢帧；丢的时候延迟不涨、把一帧摊开慢慢发也照样丢，只有降码率有用。
//
// 难处是同一条线上还有另一种丢包：一阵几十到两百毫秒，发多少都丢，降码率只会变糊，换不来流畅。两种当场分不清，所以：
// 1. 连着几拍都丢才降，抖一下不理；冗余补得回来的丢包也不理；
// 2. 降完不是慢慢往上爬，而是按“限速器的额度”算账：刚丢完额度是空的，超过量到的线路速率还能送一阵不丢，说明量低了，放开了升。
#pragma once

#include <algorithm>
#include <cstdint>
#include <deque>

namespace meridiandesk {

  /// 一次开流用一个。单位一律是“画质里选的码率”（千比特每秒，含冗余和声音），它和 RTP 层实际发的量几乎相等
  /// （4K 60 帧配 80000 时一帧 158 包 × 1040 字节 × 60 ≈ 79 Mbps），所以收包量可以直接和它比。
  class RateControl {
  public:
    /// 稳在多少，记给下次开流用
    struct Stable {
      int kbps = 0;  ///< 0 = 这次开流还没稳过，别拿去盖掉以前记的
      bool isLimit = false;  ///< 是线路只送得动这么多，不是画质只选了这么多

      /// 要不要拿它盖掉以前记的。没碰到线路上限的，只有用满了画质里选的 ceilingKbps、又不比以前记的低才算数：画质临时选低了、
      /// 正试着往上升时断开，都说明不了线路，盖掉量好的上限，下次开头又要冲过头卡一下。例外是比以前的上限高出两成：试一次只高
      /// 一成半，高这么多就是以前那次赶上线路不好，留着的话每次都从那么低开始，几分钟的连接永远升不回来
      bool replaces(const Stable &old, int ceilingKbps) const {
        return kbps > 0 && (isLimit || kbps >= std::max(ceilingKbps, old.kbps) || (old.isLimit && kbps > 1.2 * old.kbps));
      }
    };

    /// 上下限和起始值；平常用 startingAt 算，测试里直接填
    struct Limits {
      int ceilingKbps;  ///< 开流时和被控端谈好的码率，不会超过它
      int startKbps;  ///< 开流先用多少
      int floorKbps;  ///< 再差也不低于它
      int fps;  ///< 开流时谈好的帧率
      bool startIsLimit = false;  ///< 起始值就是线路上限：免得每次开流先冲过头卡一下
      bool changeStutters = false;  ///< 被控端每改一次都要重建编码器、顿一下：少改

      /// 开流时该从多少起。ceilingKbps 是谈好的码率，remembered 是上次在这台电脑上稳在多少（kbps 为 0 = 没记过）
      static Limits startingAt(int ceilingKbps, int fps, Stable remembered, bool changeStutters);
    };

    /// 一拍的收包情况，约 50 毫秒一次；包、字节、帧是从开流起的累计值，含义见 meridiandesk_common.h 的 MD_VIDEO_TICK
    struct Tick {
      std::int64_t ms;
      std::uint32_t expected, received;
      std::uint64_t bytes;
      std::uint32_t frames;
      int queueDelayMs;  ///< -1 = 被控端没给采集时刻，只看丢包
    };

    /// 从 limits.startKbps 起，还没有任何收包情况
    explicit RateControl(Limits limits);

    /// 喂一拍。要改目标时返回新的码率，不改返回 0
    int onTick(const Tick &now);

    /// 现在的目标
    int target() const { return m_target; }

    /// 记给下次开流用的。只认稳了十秒以上的：断线前那一两秒往往正在丢包，那时的目标记下来，下次在好线路上也从很低开始
    Stable stable() const { return m_stable; }

  private:
    static constexpr std::int64_t kLongAgo = 1'000'000'000;

    /// 几拍加起来，只算“正在大量发”的拍。画面不动的时候也算进去的话，一动起来就丢包时量到的速率会被
    /// 前面的空闲拉低好几倍，一刀降到十几兆（模拟里每 7 秒动 2.5 秒就是这样）
    struct Busy {
      std::int64_t ms = 0;
      int ticks = 0, lossyTicks = 0;  // 几拍；其中丢了 kBigLoss 以上的几拍
      std::uint32_t packets = 0, received = 0;  // 该到的包、到了的包
      std::uint64_t bytes = 0;

      double loss() const { return packets > 0 ? 1 - double(received) / packets : 0; }
      double receivedKbps() const { return ms > 0 ? double(bytes) * 8 / ms : 0; }
      double sentKbps() const { return received > 0 ? receivedKbps() * packets / received : 0; }
      /// 再加一拍
      void add(const Busy &tick);
    };

    /// 最近一秒里的
    Busy lastSecond() const;
    /// 到最近一拍为止连着丢了 kBigLoss 以上的那几拍，最多数 atMost 拍
    Busy losingStreak(int atMost) const;
    /// 第 i 拍（和前一拍的差）；不在大量发时 ticks 为 0
    Busy tick(std::size_t i) const;
    /// 排队一毫秒里长了几毫秒；0 = 没有一直在长（换了条更远的路、抖了一下都不算）
    double queueGrowth() const;
    /// 送到 receivedKbps、发了 sentKbps，线路有多宽。内容没用满目标时，折算成用满时能用到的目标
    double lineWidth(double receivedKbps, double sentKbps) const;
    /// 上次降了以后丢的没少，再降也没用。每次要降之前问一次，loss 是这次丢多少
    bool cuttingIsNoUse(std::int64_t nowMs, double loss);
    /// 编码器发得比目标多时，目标要按同样的比例再低一些（NVENC 的 H.264 在噪点画面上多发四成，不折算要降十几次才到位）
    double perSent(double sentKbps) const;
    /// 该降就降，返回新目标；不用降返回 0
    int cutIfLosing(std::int64_t nowMs, const Busy &second);
    /// 认定线路只送得动 lineKbps，降到它的九成。sentKbps 是编码器眼下实际发多少
    int cut(std::int64_t nowMs, double lineKbps, double sentKbps);
    /// 该升、等够了就升一步；不升返回 0
    int raise(std::int64_t nowMs, double sentKbps);
    /// 按刚收到的这一拍更新 m_carriedKbps
    void learn();
    /// 换目标，从头计“用满了多久”
    int change(std::int64_t nowMs, int kbps);

    const Limits m_limits;
    int m_target;
    std::deque<Tick> m_samples;  // 最近一秒
    std::int64_t m_quietUntil = -kLongAgo;  // 降完以后先不判断，到这个时刻
    double m_provenMs = 0;  // 现在这个目标用满了多久没出事
    double m_uncutMs = 0;  // 从上次降算起用满了多久
    std::int64_t m_changedAt = -kLongAgo;
    Stable m_stable;

    double m_lineKbps;  // 线路长期能送多少（上次降的时候真送到的）；0 = 不知道，放开了升
    double m_creditBytes;  // 从上次丢包（额度见底）算起，限速器最多攒了多少额度；用成负数还没丢，说明 m_lineKbps 量低了
    bool m_probing = false;  // 正在试着超过 m_lineKbps
    std::int64_t m_waitMs;  // 在 m_lineKbps 的九成上待多久，再试着超过它

    std::deque<Tick> m_history;  // 近半分钟，约每 250 毫秒留一个，算 m_carriedKbps 用
    double m_carriedKbps = 0;  // 已经证明线路长期送得动这么多；降了还收不住时清零（线路真的变窄了）
    double m_bigLoss;  // 丢多少才降；认出“这条线路就这样丢”以后放宽
    double m_cutLoss = 1;  // 上次降的时候丢多少
    int m_cutFrom = 0;  // 上次是从多少降下来的
    int m_backTo = 0;  // 上一刀可能是抖了一下、冤枉的：干净一会儿就直接回到这个目标；0 = 没有
    bool m_onTrial = false;  // 这样回去过；马上又丢就说明不冤枉
  };

}  // namespace meridiandesk
