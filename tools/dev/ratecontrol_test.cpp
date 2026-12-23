// T-R045-1：自动码率的规则（src/app/session/ratecontrol.*，R-045）在模拟线路上的表现。
// 线路的参数照 2026-12-22 在用户两台电脑之间量到的定（specs/001-一体化远控/evidence/smooth-scale-1222/plan.md 第 1 节）。
// 由 tools/dev/ratecontrol_test.py 编译运行；加 --trace 打印每秒的码率和丢包，调数字时看。
#include "ratecontrol.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <queue>
#include <random>
#include <string>
#include <vector>

using meridiandesk::RateControl;

namespace {

bool g_trace = false;
std::string g_traces;  // 录下来的丢包在哪个目录
constexpr int kBytes = 1040;  // 一个 RTP 包（组网隧道里包大小 1024）

/// 一条线路。send 给出包到达的时刻（毫秒），丢了返回负数。包按发出的先后喂进来。
struct Line {
    double delayMs = 10;       // 单程
    double randomLoss = 0;
    double policerKbps = 0;    // 运营商限速（RTP 层的量，已经除掉隧道多出来的一成）：超出额度的直接扔，不排队
    // 突发额度，字节：攒满时超速也先不丢，用完才丢。2026-12-22 三份实测（两次每秒换一种码率、一次固定 80）用
    // “49 Mbps + 8 MB”拟合，误差 3%～6%；歇一两秒它就满，所以大动的头一两秒看着什么事都没有
    double policerBurst = 8e6;
    double policerFromMs = 0, policerToMs = 1e12;  // 只在这段时间里限速
    std::function<double(double)> queueKbps;  // 会排队的瓶颈，随时间变；空 = 没有
    double queueMs = 100;      // 瓶颈前面最多排多久，再多就丢
    std::vector<int> scattered;  // 录下来的零星丢包：每 1/60 秒丢百分之几（见 scatteredLoss）；和码率无关；空 = 没有
    std::function<bool(double)> lost;  // 这一刻发的全丢；空 = 没有
    std::function<double(double)> extraMs;  // 换到更远的路，多走几毫秒，随时间变；空 = 没有
    double jitterMs = 0;       // 到达时刻平均再晚这么多
    std::function<double(double)> stallUntil;  // Wi-Fi 离开信道：这时刻到的包拖到什么时候一起到；空 = 没有

    double tokens = 8e6, tokenAt = 0, freeAt = 0;
    std::mt19937 rng {7};

    double send(double t)
    {
        if (policerKbps > 0 && t >= policerFromMs && t < policerToMs) {
            tokens = std::min(policerBurst, tokens + (t - tokenAt) * policerKbps / 8);
            tokenAt = t;
            if (tokens < kBytes) {
                return -1;
            }
            tokens -= kBytes;
        }
        if (queueKbps) {
            const double start = std::max(t, freeAt);
            if (start - t > queueMs) {
                return -1;
            }
            t = freeAt = start + kBytes * 8 / queueKbps(t);
        }
        if (!scattered.empty() && std::uniform_real_distribution<>(0, 100)(rng) < scattered[static_cast<size_t>(t * 60 / 1000) % scattered.size()]) {
            return -1;
        }
        if (randomLoss > 0 && std::uniform_real_distribution<>(0, 1)(rng) < randomLoss) {
            return -1;
        }
        if (lost && lost(t)) {
            return -1;
        }
        t += delayMs + (extraMs ? extraMs(t) : 0) + (jitterMs > 0 ? std::exponential_distribution<>(1 / jitterMs)(rng) : 0);
        return stallUntil ? std::max(t, stallUntil(t)) : t;
    }
};

/// 画面内容：这一帧占目标码率一帧份额的多少（1 = 整屏在动，用满）；负数 = 这一刻不发帧
using Content = std::function<double(int frame)>;
double motion(int) { return 1; }

struct Second {
    double sent = 0, lost = 0, target = 0;
    int frames = 0, broken = 0;
};

struct Result {
    std::vector<Second> seconds;
    std::vector<std::pair<double, int>> changes;  // （毫秒，新目标），第一个是起始值
    int finalTarget = 0;
    RateControl::Stable stable;
    double seenStable() const { return stable.kbps ? stable.kbps : finalTarget; }
    double meanBetween(int from, int to) const
    {
        double sum = 0;
        for (int i = from; i < to; ++i) {
            sum += seconds[i].target;
        }
        return sum / (to - from);
    }

    double lossBetween(int from, int to) const
    {
        double sent = 0, lost = 0;
        for (int i = from; i < to; ++i) {
            sent += seconds[i].sent;
            lost += seconds[i].lost;
        }
        return lost / sent;
    }
    int brokenBetween(int from, int to) const
    {
        int n = 0;
        for (int i = from; i < to; ++i) {
            n += seconds[i].broken;
        }
        return n;
    }
    int cutsBetween(double from, double to) const
    {
        int n = 0;
        for (size_t i = 1; i < changes.size(); ++i) {
            n += changes[i].second < changes[i - 1].second && changes[i].first >= from * 1000 && changes[i].first < to * 1000;
        }
        return n;
    }
    /// 目标最后一次低于 kbps 之后过了多久（秒）；一直低于则返回总长
    double reached(int kbps, double from = 0) const
    {
        for (const auto& c : changes) {
            if (c.first >= from * 1000 && c.second >= kbps) {
                return c.first / 1000;
            }
        }
        return 1e9;
    }
};

/// 被控端 + 线路 + 收包计数 + 规则，按时间推进。被控端每秒 60 帧，命令在路上走一个单程，下一帧生效。
/// encoder：要它编多少 kbps 时真出多少；空 = 要多少出多少
Result run(Line line, RateControl control, double seconds, const Content& content = motion, bool hostStamps = true, const char* name = "",
           const std::function<double(double)>& encoder = {})
{
    struct Arrival {
        double at;
        bool firstOfFrame;
        uint32_t frame;
        double sentAt;
        uint32_t seq;
        bool operator>(const Arrival& o) const { return at > o.at || (at == o.at && seq > o.seq); }
    };
    std::priority_queue<Arrival, std::vector<Arrival>, std::greater<>> inFlight;
    std::vector<std::pair<double, int>> commands;  // 到被控端的时刻、码率
    Result r;
    r.seconds.resize(static_cast<size_t>(seconds) + 1);
    r.changes.emplace_back(0, control.target());
    int hostKbps = control.target();
    uint32_t seq = 0, highest = 0, received = 0, sentFrames = 0, highestFrame = 0;
    uint64_t bytes = 0;
    double lastTick = -1e9, fastest = 1e9;
    int delay = -1;

    const auto deliver = [&](double until) {
        while (!inFlight.empty() && inFlight.top().at <= until) {
            const Arrival a = inFlight.top();
            inFlight.pop();
            highest = std::max(highest, a.seq + 1);
            highestFrame = std::max(highestFrame, a.frame);  // 帧号走到这里，前面的都算走过
            ++received;
            bytes += kBytes;
            if (a.firstOfFrame && hostStamps) {
                fastest = std::min(fastest, a.at - a.sentAt);
                delay = static_cast<int>(a.at - a.sentAt - fastest);
            }
            if (a.at - lastTick >= 50) {
                lastTick = a.at;
                if (const int kbps = control.onTick({static_cast<int64_t>(a.at), highest, received, bytes, highestFrame, delay})) {
                    commands.emplace_back(a.at + line.delayMs, kbps);
                    r.changes.emplace_back(a.at, kbps);
                }
            }
        }
    };

    for (int frame = 0; frame < seconds * 60; ++frame) {
        const double now = frame * 1000.0 / 60;
        deliver(now);
        for (const auto& c : commands) {
            if (c.first <= now) {
                hostKbps = c.second;
            }
        }
        const double share = content(frame);
        if (share < 0) {
            continue;
        }
        const int packets = std::max(3, static_cast<int>(std::lround(share * (encoder ? encoder(hostKbps) : hostKbps) * 1000 / 60 / 8 / kBytes)));
        int got = 0;
        Second& s = r.seconds[static_cast<size_t>(now / 1000)];
        for (int i = 0; i < packets; ++i) {
            const double at = line.send(now + i * 5.0 / packets);  // 一帧到对面摊开约 5 毫秒（实测 5～8）
            if (at >= 0) {
                inFlight.push({at, i == 0, sentFrames, now, seq});
                ++got;
            }
            ++seq;
        }
        ++sentFrames;
        s.sent += packets;
        s.lost += packets - got;
        ++s.frames;
        s.broken += got < std::ceil(packets / 1.2);  // 冗余 20%：六包里最多丢一包
        s.target = hostKbps;
    }
    r.finalTarget = control.target();
    r.stable = control.stable();
    if (g_trace) {
        std::printf("--- %s: broken %d of %.0f frames, %d after 8 s, %d cuts\n", name, r.brokenBetween(0, static_cast<int>(seconds)), seconds * 60,
                    r.brokenBetween(8, static_cast<int>(seconds)), r.cutsBetween(0, seconds));
        for (size_t i = 0; i + 1 < r.seconds.size(); ++i) {
            const Second& s = r.seconds[i];
            std::printf("%3zu s  target %5.1f  sent %5.1f Mbps  loss %5.1f%%  broken %d/%d\n", i, s.target / 1000,
                        s.sent * kBytes * 8 / 1e6, 100 * s.lost / std::max(1.0, s.sent), s.broken, s.frames);
        }
        for (const auto& c : r.changes) {
            std::printf("   %8.2f s -> %d\n", c.first / 1000, c.second);
        }
        std::printf("   stable %d%s\n", r.stable.kbps, r.stable.isLimit ? " (limit)" : "");
    }
    return r;
}

Line policed(double kbps = 49'000, double burst = 0)
{
    Line l;
    l.policerKbps = kbps;
    l.policerBurst = l.tokens = burst > 0 ? burst : kbps / 49'000 * 8e6;  // 限速器一般按“几秒的量”配额度
    return l;
}

/// 2026-12-22 23:00 在同一条线路上录的（evidence/smooth-scale-1222）：一阵一阵丢几十到两百毫秒，发 40 Mbps 平均丢 2.3%，发 20 Mbps 也丢 0.6%。
/// 从第 from 秒开始用，绕回开头
Line scatteredLoss(const char* file, int from = 0)
{
    Line l;
    std::ifstream in(g_traces + "/" + file);
    for (int percent; in >> percent;) {
        l.scattered.push_back(percent);
    }
    EXPECT_EQ(l.scattered.size(), 1800u) << file;
    std::rotate(l.scattered.begin(), l.scattered.begin() + from * 60, l.scattered.end());
    return l;
}

RateControl::Limits limits(int start = 40'000) { return {80'000, start, 2'000, 60}; }

}  // namespace

// 先确认模拟的限速线路和量到的一样，否则后面的结论没意义。照 udp_1797946422 的发法：45、55、60、65、69 每样一秒轮着来，
// 实测前 5 秒一包不丢（额度还没用完），之后平均丢 0%、7%、17%、23%、27%
TEST(SimulatedLine, LosesWhatWasMeasured)
{
    Line line = policed();
    const double kbps[] = {45'000, 55'000, 60'000, 65'000, 69'000}, measured[] = {0, 7, 17, 23, 27};
    double lost[5] = {}, sent[5] = {}, lostEarly = 0;
    for (int frame = 0; frame < 35 * 60; ++frame) {
        const int second = frame / 60, kind = second % 5, packets = static_cast<int>(kbps[kind] * 1000 / 60 / 8 / kBytes);
        for (int i = 0; i < packets; ++i) {
            const bool gone = line.send(frame * 1000.0 / 60 + i * 5.0 / packets) < 0;
            (second < 5 ? lostEarly : lost[kind]) += gone;
            sent[kind] += second >= 10;  // 第二轮额度正在用完，两边都不算
        }
        if (second < 10) {
            std::fill(lost, lost + 5, 0);
        }
    }
    EXPECT_EQ(lostEarly, 0);
    for (int k = 0; k < 5; ++k) {
        EXPECT_NEAR(100 * lost[k] / sent[k], measured[k], 5) << kbps[k];
    }
}

// 另一组实测（plan.md 第 1 节，没参加上面的拟合）：歇过以后连续发 80，2.28 秒才开始丢；连续发 65，3.77 秒
TEST(SimulatedLine, StartsLosingWhenMeasured)
{
    const std::pair<double, double> measured[] = {{80'000, 2.28}, {65'000, 3.77}};
    for (const auto& [kbps, seconds] : measured) {
        Line line = policed();
        const double gapMs = kBytes * 8 / kbps;
        double t = 0;
        while (t < 20'000 && line.send(t) >= 0) {
            t += gapMs;
        }
        EXPECT_NEAR(t / 1000, seconds, 0.15 * seconds) << kbps;
    }
}

// 用户的线路，从 80 Mbps 起（旧做法的码率）：要很快降到线路装得下，以后不再成片坏帧
TEST(RateControl, StopsLossOnThePolicedLineWithinASecond)
{
    const Result r = run(policed(), RateControl(limits(80'000)), 60, motion, true, "policed, start 80");
    EXPECT_LE(r.brokenBetween(0, 60), 15);       // 全程 3600 帧；突发额度两秒用完，开始丢到降下来不到四分之一秒
    EXPECT_EQ(r.brokenBetween(3, 60), 0);        // 之后一帧都不坏，试探也不坏
    EXPECT_LT(r.lossBetween(3, 60), 0.01);
    EXPECT_GE(r.finalTarget, 42'000);            // 也不能降过头：线路装得下 52
    EXPECT_LE(r.finalTarget, 54'000);
    EXPECT_NEAR(r.stable.kbps, 49'000, 5'000);
    EXPECT_TRUE(r.stable.isLimit);
}

// 默认起始值 40 Mbps：开头不丢，升过头也只是一下
TEST(RateControl, DefaultStartNeverFreezesOnThePolicedLine)
{
    const Result r = run(policed(), RateControl(limits()), 60, motion, true, "policed, start 40");
    EXPECT_LE(r.brokenBetween(0, 60), 15);
    EXPECT_EQ(r.brokenBetween(10, 60), 0);
    EXPECT_GE(r.finalTarget, 42'000);
}

// 上次记住的值：开流就稳，不再冲过头
TEST(RateControl, RememberedStartDoesNotOvershoot)
{
    RateControl::Limits l = limits(47'000);
    l.startIsLimit = true;
    const Result r = run(policed(), RateControl(l), 60, motion, true, "policed, remembered 47");
    EXPECT_EQ(r.brokenBetween(0, 60), 0);
    EXPECT_GE(r.finalTarget, 45'000);
    // 换到好线路（在家连同一个局域网）也升得上去
    const Result lan = run(Line(), RateControl(l), 60, motion, true, "clean, remembered 47");
    EXPECT_LE(lan.reached(80'000), 50);
}

// 限速档位不止一种，从哪头起都要收得住：开头冲过头那一下最多坏一秒（从 20 起要 12 秒才升到头），之后一帧都不坏；码率用到线路的七成以上
TEST(RateControl, SettlesOnAnyPolicedLine)
{
    for (const double line : {12'000, 18'000, 25'000, 35'000, 45'000, 60'000, 72'000}) {
        for (const int start : {20'000, 40'000, 80'000}) {
            const Result r = run(policed(line), RateControl(limits(start)), 90, motion, true, "sweep");
            EXPECT_LE(r.brokenBetween(0, 90), 65) << line << " from " << start;
            EXPECT_EQ(r.brokenBetween(15, 90), 0) << line << " from " << start;
            EXPECT_GE(r.seenStable(), 0.7 * line) << line << " from " << start;
        }
    }
}

// 额度很小的限速器（一超就丢，别家线路可能这样）：丢得早，但超一点只丢一点，冗余补得回来：开头那一下以后一帧都不坏，也不能一降到底
TEST(RateControl, SettlesOnAPolicerWithoutBurstAllowance)
{
    for (const double line : {18'000, 35'000, 49'000}) {
        for (const int start : {20'000, 40'000, 80'000}) {
            const Result r = run(policed(line, 110'000), RateControl(limits(start)), 300, motion, true, "shallow");
            EXPECT_LE(r.brokenBetween(0, 10), 45) << line << " from " << start;
            EXPECT_EQ(r.brokenBetween(10, 300), 0) << line << " from " << start;
            EXPECT_LE(r.cutsBetween(120, 300), 4) << line << " from " << start;
            EXPECT_GE(r.seenStable(), 0.7 * line) << line << " from " << start;
        }
    }
}

// 慢线路配了大额度（突发额度骗得过“线路变宽了”的判断）：会多冲几次，但坏帧不能连成片
TEST(RateControl, BigBurstOnASlowLineIsSurvivable)
{
    const Result r = run(policed(20'000, 8e6), RateControl(limits()), 120, motion, true, "policed 20 with 8 MB");
    EXPECT_LE(r.brokenBetween(20, 120), 100);
    EXPECT_GE(r.stable.kbps, 14'000);
}

// 稳下来以后不来回摆：试探越来越少
TEST(RateControl, SettlesInsteadOfOscillating)
{
    const Result r = run(policed(), RateControl(limits(80'000)), 600, motion, true, "policed, 10 min");
    EXPECT_LE(r.cutsBetween(60, 120), 4);
    EXPECT_LE(r.cutsBetween(300, 600), 5);
    EXPECT_EQ(r.brokenBetween(3, 600), 0);
    EXPECT_LT(r.lossBetween(10, 600), 0.015);
}

// 干净的千兆线：满码率，一次都不降
TEST(RateControl, CleanLineReachesFullRateInSevenSeconds)
{
    const Result r = run(Line(), RateControl(limits()), 30, motion, true, "clean");
    EXPECT_LE(r.reached(80'000), 7);
    EXPECT_EQ(r.cutsBetween(0, 30), 0);
    EXPECT_EQ(r.stable.kbps, 80'000);  // 下次直接从满码率起
    EXPECT_FALSE(r.stable.isLimit);
}

// 会排队的瓶颈（家用路由器）：趁排队变长就降，不等它丢
TEST(RateControl, QueueingBottleneckIsCutBeforeFramesBreak)
{
    Line l;
    l.queueKbps = [](double) { return 60'000.0; };
    const Result r = run(l, RateControl(limits(80'000)), 60, motion, true, "queue 60");
    EXPECT_LE(r.brokenBetween(0, 60), 5);
    EXPECT_LE(r.stable.kbps, 60'000);
    EXPECT_GE(r.stable.kbps, 42'000);
    // 只超一点点（6%），丢的冗余全补得回来，但排队会一直排满：也要降
    l.queueKbps = [](double) { return 75'000.0; };
    EXPECT_LE(run(l, RateControl(limits(80'000)), 10, motion, true, "queue 75").finalTarget, 75'000);
    l.queueKbps = [](double) { return 60'000.0; };
    // 对面没给采集时刻：看不到排队，等丢了再降，也要收得住
    const Result blind = run(l, RateControl(limits(80'000)), 60, motion, false, "queue 60, no capture time");
    EXPECT_EQ(blind.brokenBetween(3, 60), 0);
    EXPECT_GE(blind.stable.kbps, 42'000);
}

// Wi-Fi 每隔一两秒离开信道 50～230 毫秒，然后一起到：不是线路不够，一次都不能降
TEST(RateControl, WifiStallsAreNotCongestion)
{
    Line l;
    std::vector<std::pair<double, double>> stalls;
    std::mt19937 rng(3);
    for (double t = 500; t < 120'000; t += std::uniform_real_distribution<>(700, 2500)(rng)) {
        stalls.emplace_back(t, t + std::uniform_real_distribution<>(50, 230)(rng));
    }
    l.stallUntil = [stalls](double t) {
        for (const auto& s : stalls) {
            if (t >= s.first && t < s.second) {
                return s.second;
            }
        }
        return t;
    };
    const Result r = run(l, RateControl(limits()), 120, motion, true, "wifi stalls");
    EXPECT_EQ(r.cutsBetween(0, 120), 0);
    EXPECT_LE(r.reached(80'000), 15);
}

// 整条线每 20 秒断半秒（一个包都没有，也就没有拍）：码率没有错，恢复后照原样
TEST(RateControl, ShortBlackoutKeepsTheTarget)
{
    RateControl control(limits(80'000));
    uint32_t expected = 0, received = 0;
    for (int64_t ms = 0; ms < 60'000; ms += 50) {
        expected += 480;  // 80 Mbps 时 50 毫秒的包数
        if (ms % 20'000 >= 19'500) {
            continue;
        }
        received += 480;
        EXPECT_EQ(control.onTick({ms, expected, received, uint64_t(received) * kBytes, uint32_t(ms * 60 / 1000), 0}), 0) << ms;
    }
}

// 1% 随机丢包，冗余补得回来：不该一路降下去，也照样升到满
TEST(RateControl, OnePercentRandomLossDoesNotCollapse)
{
    Line l;
    l.randomLoss = 0.01;
    const Result r = run(l, RateControl(limits()), 120, motion, true, "1% random loss");
    EXPECT_LE(r.reached(80'000), 15);
    EXPECT_GE(r.finalTarget, 72'000);
    EXPECT_LE(r.cutsBetween(0, 120), 1);
}

// 零星丢包：抖一下不等于线路装不下。发 40 兆丢 2.3%、发 20 兆也丢 0.6% 的时候，降码率换不来流畅，只会变糊
// （2026-12-22 第一次在真线路上跑，三次各丢了几十个包就从 40 一路降到 8 Mbps）
TEST(RateControl, ScatteredLossDoesNotRuinThePicture)
{
    const Content uneven = [](int f) { return f / 60 % 3 ? 1.0 : 0.3; };  // 三秒里有一秒画面简单
    for (const char* file : {"loss-40M.txt", "loss-20M.txt"}) {
        for (const double cap : {0.0, 49'000.0}) {
            for (const bool full : {true, false}) {
                double worst = 1e9, sum = 0;
                for (int from = 0; from < 30; from += 3) {
                    Line l = scatteredLoss(file, from);
                    if (cap > 0) {
                        l.policerKbps = cap;
                    }
                    const double mean = run(l, RateControl(limits()), 60, full ? Content(motion) : uneven, true, file).meanBetween(0, 60);
                    worst = std::min(worst, mean);
                    sum += mean / 10;
                }
                EXPECT_GE(worst, full ? 32'000 : 8'000) << file << " cap " << cap << " full " << full;
                EXPECT_GE(sum, full ? 38'000 : 18'000) << file << " cap " << cap << " full " << full;
            }
        }
    }
}

// 编码器发得比目标多（NVENC 的 H.264 在噪点画面上多四成）：一次降到位，不是每次 5% 降十几次
TEST(RateControl, OvershootingEncoderIsCutInOneStep)
{
    const Content overshoot = [](int) { return 1.4; };
    const Result r = run(policed(), RateControl(limits(80'000)), 60, overshoot, true, "encoder sends 40% more");
    EXPECT_LE(r.brokenBetween(0, 60), 40);
    EXPECT_EQ(r.brokenBetween(5, 60), 0);
    EXPECT_GE(r.finalTarget, 27'000);
}

// 线路从 80 以上突然掉到 20，30 秒后恢复：降得快；在 20 附近栽过几次，恢复后要一分多钟才敢回到满
TEST(RateControl, FollowsACapacityDropAndRecovers)
{
    for (const bool queueing : {true, false}) {
        Line l;
        l.queueKbps = [](double t) { return t > 20'000 && t < 50'000 ? 20'000.0 : 200'000.0; };
        if (!queueing) {
            l.queueMs = 12;  // 几乎没有缓冲：超了就丢，看不到排队
        }
        const Result r = run(l, RateControl(limits(80'000)), 150, motion, true, queueing ? "drop 80-20-80, queue" : "drop 80-20-80, no buffer");
        EXPECT_LE(r.brokenBetween(20, 25), 70);
        EXPECT_EQ(r.brokenBetween(25, 50), 0);
        EXPECT_GE(r.seconds[45].target, 12'000);
        EXPECT_LE(r.reached(80'000, 50), 125);
        EXPECT_EQ(r.brokenBetween(60, 150), 0);
    }
}

// 线路从 80 以上变成 45：降到 40 已经干净，按以前的证明回到 80 又丢，就得认了，不能来回跳
TEST(RateControl, NarrowerLineIsAcceptedAfterOneTry)
{
    Line l;
    l.queueKbps = [](double t) { return t > 20'000 ? 45'000.0 : 200'000.0; };
    l.queueMs = 12;
    const Result r = run(l, RateControl(limits(80'000)), 80, motion, true, "80 to 45");
    EXPECT_LE(r.brokenBetween(20, 80), 40);
    EXPECT_EQ(r.brokenBetween(25, 80), 0);
}

// 桌面不动，偶尔一下（点开窗口、切页面）：说明不了线路，不升也不降；真动起来时该丢还是会降
TEST(RateControl, IdleScreenTellsNothing)
{
    const Content idle = [](int f) { return f % 240 == 0 ? 1.0 : f % 2 == 0 ? 0.01 : -1.0; };  // 每 4 秒一帧大的，其余每秒 30 帧小的
    // 没有突发额度可用的线路：每帧大的都丢掉一截，但一帧说明不了线路装不装得下
    const Line tight = policed(49'000, 60'000);
    const Result r = run(tight, RateControl(limits(80'000)), 120, idle, true, "idle with single bursts");
    EXPECT_EQ(r.changes.size(), 1u);
    // Mac 的编码器关键帧可以比一帧份额大几倍，掉几个包也不算线路不够
    const Content big = [](int f) { return f % 240 == 0 ? 3.0 : f % 2 == 0 ? 0.01 : -1.0; };
    EXPECT_EQ(run(tight, RateControl(limits(80'000)), 120, big, true, "idle with big bursts").changes.size(), 1u);
}

// 停着停着突然大动、一动就丢：丢之前那段空闲不能算进速率，不然一刀降到底
TEST(RateControl, MotionAfterStillnessIsNotUnderestimated)
{
    const Content work = [](int f) { return f % 420 >= 270 ? 1.0 : f % 2 == 0 ? 0.01 : -1.0; };  // 停 4.5 秒动 2.5 秒
    const Result r = run(policed(49'000, 60'000), RateControl(limits(80'000)), 14, work, true, "still, then motion");
    ASSERT_GE(r.changes.size(), 2u);
    for (const auto& c : r.changes) {
        EXPECT_GE(c.second, 38'000) << c.first;
    }
}

// 办公时的样子：动 2～3 秒停几秒。大动那一下不能每次都坏一片
TEST(RateControl, BurstsOfMotionOnThePolicedLine)
{
    const Content work = [](int f) { return f % 420 < 150 ? 1.0 : f % 2 == 0 ? 0.01 : -1.0; };  // 7 秒里动 2.5 秒
    const Result r = run(policed(), RateControl(limits()), 180, work, true, "2.5 s of motion every 7 s");
    EXPECT_LE(r.brokenBetween(0, 180), 30);
    EXPECT_GE(r.finalTarget, 42'000);
}

// 一直丢百分之二三、和发多少无关（跨网、信号弱）：冗余全补得回来，降了照样丢，不该降
TEST(RateControl, SteadyNoiseIsNotCongestion)
{
    for (const double loss : {0.015, 0.02, 0.025, 0.03, 0.04}) {
        Line l;
        l.randomLoss = loss;
        const Result r = run(l, RateControl(limits()), 300, motion, true, "steady loss");
        EXPECT_GE(r.meanBetween(30, 300), 70'000) << loss;
        // 画质选得低时一秒没几个包，偶然多丢几个不能当真
        RateControl::Limits low {5'000, 5'000, 2'000, 60};
        EXPECT_GE(run(l, RateControl(low), 300, motion, true, "steady loss at 5 Mbps").meanBetween(30, 300), 4'200) << loss;
    }
    // 本来就丢，又装不下：还是要降到装得下
    Line both = policed();
    both.randomLoss = 0.025;
    const Result r = run(both, RateControl(limits()), 300, motion, true, "steady loss on the policed line");
    EXPECT_LE(r.meanBetween(30, 300), 52'000);
    EXPECT_GE(r.meanBetween(30, 300), 38'000);
    EXPECT_LE(r.brokenBetween(15, 300), 60);
}

// 好线路上断了一下（切路由、Wi-Fi 换点）：一帧到十几帧全没了，然后照常。码率没有错，一次都不降
TEST(RateControl, DropoutIsNotCongestion)
{
    for (const double gapMs : {17.0, 33.0, 50.0, 80.0, 100.0, 130.0, 200.0}) {
        for (int phase = 0; phase < 10; ++phase) {
            Line l;
            l.lost = [=](double t) { return t >= 5000 + phase * 7 && t < 5000 + phase * 7 + gapMs; };
            const Result r = run(l, RateControl(limits(80'000)), 12, motion, true, "dropout");
            EXPECT_GE(r.seconds[7].target, 72'000) << gapMs << " ms, phase " << phase;
        }
    }
}

// 30 帧的电影在 60 帧的流里：一秒只发得出目标的一半，也升得上去；120 帧的流里放 60 帧的内容一样
TEST(RateControl, HalfRateContentStillRaisesTheTarget)
{
    const Content film = [](int f) { return f % 2 == 0 ? 0.95 : -1.0; };
    const Result r = run(Line(), RateControl(limits(8'000)), 60, film, true, "30 fps film from 8 Mbps");
    EXPECT_LE(r.reached(80'000), 40);
    const Result limited = run(policed(20'000), RateControl(limits()), 120, film, true, "30 fps film on a 20 Mbps line");
    EXPECT_LE(limited.brokenBetween(30, 120), 10);  // 升到头要碰一次才知道
    EXPECT_GE(limited.finalTarget, 17'000);
}

// 桌面不动时别人在下载、Wi-Fi 忙，延迟慢慢涨几十毫秒又回去：说明不了线路，一次都不降（原来一刀降到 2，再动起来糊 40 秒）
TEST(RateControl, QueueOnAStillDesktopTellsNothing)
{
    const Content still = [](int f) { return f % 2 == 0 ? 0.01 : -1.0; };
    for (const double peak : {16.0, 30.0, 60.0}) {
        for (int phase = 0; phase < 10; ++phase) {
            Line l;
            l.extraMs = [=](double t) { return std::clamp((t - 20'000 - phase * 7) / 400, 0.0, 1.0) * (t < 21'000 ? peak : 0); };
            EXPECT_EQ(run(l, RateControl(limits(80'000)), 30, still, true, "delay bump on a still desktop").changes.size(), 1u) << peak << " ms, phase " << phase;
        }
    }
}

// 同一条坏线路（录的，一阵一阵丢）：放 30 帧的电影、动一阵停一阵，只用掉目标的一部分，不能拿用掉的当线路的宽度一刀刀降到底
// （原来电影平均 11 Mbps，一直在动 74）。改一次就顿一下的编码器更不能：原来一直在动 20、办公 31，还顿二十几下
TEST(RateControl, PartlyUsedTargetIsNotTheLineWidth)
{
    const Content film = [](int f) { return f % 2 == 0 ? 0.95 : -1.0; };
    const Content office = [](int f) { return f % 420 < 150 ? 1.0 : f % 2 == 0 ? 0.01 : -1.0; };
    const auto mean = [](const Content& content, bool stutters, const char* name) {
        double sum = 0;
        for (const int from : {0, 6, 12, 18, 24}) {  // 从录音的哪一秒开始，结果差得很多，要取平均
            const Result r = run(scatteredLoss("loss-40M.txt", from), RateControl(RateControl::Limits::startingAt(80'000, 60, {}, stutters)), 400, content, true, name);
            sum += r.meanBetween(0, 400) / 5;
            if (stutters) {
                EXPECT_LE(r.cutsBetween(0, 400), 8) << name << " from " << from;
            }
        }
        return sum;
    };
    EXPECT_GE(mean(film, false, "film, recorded loss"), 45'000);
    EXPECT_GE(mean(motion, true, "stutters, motion, recorded loss"), 65'000);
    EXPECT_GE(mean(office, true, "stutters, office, recorded loss"), 65'000);
}

// 线路不管发多少都丢 7%、10%：降了照样丢，要认出来回到原来的码率（原来一刀刀降到 2 Mbps）。冗余补得回大多数
TEST(RateControl, LossThatDoesNotDependOnTheRate)
{
    const Content film = [](int f) { return f % 2 == 0 ? 0.95 : -1.0; };
    for (const double loss : {0.07, 0.10}) {
        for (const bool stutters : {false, true}) {
            for (const Content& content : {Content(motion), film}) {
                Line l;
                l.randomLoss = loss;
                const Result r = run(l, RateControl(RateControl::Limits::startingAt(80'000, 60, {}, stutters)), 300, content, true, "loss at any rate");
                EXPECT_GE(r.meanBetween(30, 300), 60'000) << loss << (stutters ? " stutters" : "");
            }
        }
    }
}

// 先好一分钟，再变成限速线路，动两秒半停几秒：以前证明过的高码率只再试一两次。停着的时间不能算成“回去以后没出事”
// （原来每动一次都坏一片，400 秒里坏 280 帧）
TEST(RateControl, StillnessDoesNotProveTheOldRate)
{
    const Content work = [](int f) { return f < 3'780 || (f - 3'780) % 420 < 150 ? 1.0 : f % 2 == 0 ? 0.01 : -1.0; };
    Line good = policed();
    good.policerFromMs = 63'000;
    const Result r = run(good, RateControl(limits(80'000)), 460, work, true, "good minute, then bursts on the policed line");
    EXPECT_LE(r.brokenBetween(60, 460), 60);
}

// 线路只有 10 Mbps，窗口里放个视频要 16：不到目标的四分之一也看得见在丢（原来每帧都坏，一次都不降）
TEST(RateControl, SlowLineIsSeenWithoutFullMotion)
{
    const Content window = [](int) { return 0.2; };
    const Result r = run(policed(10'000), RateControl(limits(80'000)), 120, window, true, "video in a window on a 10 Mbps line");
    EXPECT_LE(r.brokenBetween(20, 120), 60);
}

// 画面只动一点（用一成多），线路零星丢包：一拍就四五十个包，碰巧丢几个就过 8%，连着三拍说明不了线路。原来一刀从 40 砍到 20，好几分钟回不来
TEST(RateControl, LightPictureIsNotCutByScatteredLoss)
{
    const Content light = [](int) { return 0.15; };
    const Content scrolling = [](int f) { return f % 60 < 20 ? 1.0 : 0.1; };
    for (int seed = 1; seed <= 5; ++seed) {
        Line l;
        l.rng.seed(seed);
        l.randomLoss = 0.03;
        EXPECT_EQ(run(l, RateControl(limits()), 120, light, true, "15% used, 3% lost").cutsBetween(0, 120), 0) << seed;
        l.randomLoss = 0.05;
        EXPECT_GE(run(l, RateControl(limits()), 180, scrolling, true, "scrolling now and then, 5% lost").meanBetween(30, 180), 70'000) << seed;
        const Line recorded = scatteredLoss("loss-20M.txt", seed * 5);
        EXPECT_EQ(run(recorded, RateControl(limits()), 120, light, true, "15% used, recorded loss").cutsBetween(0, 120), 0) << seed;
    }
}

// Mac 编 4K 视频：给 63 用 63，给 20 只用 4（M1 实测）。线路有 10 秒只剩 22，降到 20 以后要能自己升回来（原来停在 20，画面一直糊）
TEST(RateControl, EncoderThatUsesLittleOfALowRateStillRises)
{
    Line l = policed(22'000);
    l.policerFromMs = 20'000;
    l.policerToMs = 30'000;
    const auto mac = [](double asked) { return asked <= 20'500 ? 0.22 * asked : asked; };
    const Result r = run(l, RateControl(limits(80'000)), 120, motion, true, "10 s of 22 Mbps, Mac 4K encoder", mac);
    EXPECT_LE(r.meanBetween(28, 30), 30'000);  // 先确认真降下来过
    EXPECT_LE(r.reached(70'000, 35), 75);
}

// 换到更远的路（VPN 改走中继，延迟多 60 毫秒，不丢包）：不是在排队，码率不动
TEST(RateControl, LongerPathIsNotAQueue)
{
    for (const double jitter : {1.0, 4.0, 10.0}) {
        int cuts = 0;
        for (int seed = 0; seed < 20; ++seed) {
            Line l;
            l.extraMs = [](double t) { return t >= 8'000 ? 60.0 : 0.0; };
            l.jitterMs = jitter;
            l.rng.seed(seed);
            cuts += run(l, RateControl(limits(80'000)), 20, motion, true, "path 60 ms longer").cutsBetween(0, 20);
        }
        EXPECT_LE(cuts, 2) << jitter;
    }
}

// 晚高峰：线路有几分钟只有 20，之后恢复。几分钟内要回得来，不能比断开重连还慢
TEST(RateControl, RecoversAfterALongBadPeriod)
{
    for (const int minutes : {6, 8, 10}) for (const bool office : {false, true}) {
        const double end = 20 + minutes * 60;
        const Content work = [office](int f) { return !office || f % 420 < 150 ? 1.0 : f % 2 == 0 ? 0.01 : -1.0; };
        Line l;
        l.queueKbps = [end](double t) { return t > 20'000 && t < end * 1000 ? 20'000.0 : 200'000.0; };
        const Result r = run(l, RateControl(limits(80'000)), end + 300, work, true, "bad minutes");
        EXPECT_LE(r.reached(40'000, end), end + (office ? 240 : 90)) << minutes << " minutes";
        EXPECT_LE(r.brokenBetween(25, static_cast<int>(end)), 60);
    }
}

// 比 8 Mbps 还慢的线路（酒店、手机热点）：糊，但是在动
TEST(RateControl, VerySlowLineStillShowsAMovingPicture)
{
    for (const double line : {4'000, 6'000}) {
        const Result r = run(policed(line), RateControl(limits()), 120, motion, true, "very slow line");
        EXPECT_EQ(r.brokenBetween(40, 120), 0) << line;
        EXPECT_GE(r.finalTarget, 0.7 * line);
    }
}

// 记给下次的只能是稳过的：断线前几秒正在丢包，那时的目标不能记
TEST(RateControl, OnlyAStableRateIsRemembered)
{
    for (const double bad : {0.1, 0.2, 0.3, 0.6}) {
        for (const double lastMs : {1000.0, 2000.0, 4000.0}) {
            Line l;
            l.lost = [=](double t) { return t >= 60'000 - lastMs && std::fmod(t * 7919, 1.0) < bad; };
            const Result r = run(l, RateControl(limits(80'000)), 60, motion, true, "bad end");
            EXPECT_EQ(r.stable.kbps, 80'000) << bad << " for " << lastMs;
        }
    }
    // 刚降完、还没稳就断开也一样
    Line dip;
    dip.lost = [](double t) { return t >= 56'000 && t < 58'000 && std::fmod(t * 7919, 1.0) < 0.3; };
    EXPECT_EQ(run(dip, RateControl(limits(80'000)), 60, motion, true, "dip near the end").stable.kbps, 80'000);
    // 正在试着超过上限时断开：记的是上限，不是试的那个数，不然下次一开流就冲过头
    for (int seconds = 60; seconds < 100; ++seconds) {
        EXPECT_LE(run(policed(), RateControl(limits(80'000)), seconds, motion, true, "stop while probing").stable.kbps, 51'000) << seconds;
    }
    // 从头到尾没稳过：什么都不给，以前记的留着
    Line bad;
    bad.randomLoss = 0.3;
    EXPECT_EQ(run(bad, RateControl(limits()), 30, motion, true, "never stable").stable.kbps, 0);
}

// 改一次就要重建编码器、顿一下的被控端：从谈好的码率起，好线路上一次都不改；限速线路上降下来以后很少改
TEST(RateControl, FewChangesWhenEachOneStutters)
{
    RateControl::Limits l = RateControl::Limits::startingAt(80'000, 60, {}, true);
    EXPECT_EQ(l.startKbps, 80'000);
    EXPECT_EQ(run(Line(), RateControl(l), 120, motion, true, "stutters, clean").changes.size(), 1u);
    const RateControl::Limits known = RateControl::Limits::startingAt(80'000, 60, {40'000, true}, true);
    EXPECT_LE(run(Line(), RateControl(known), 170, motion, true, "stutters, clean, remembered 40").changes.size(), 4u);
    const Result r = run(policed(), RateControl(l), 600, motion, true, "stutters, policed");
    EXPECT_LE(r.brokenBetween(0, 60), 18);  // 要连丢五拍才降，比别的编码器多坏两三帧，换来不为零星丢包重建
    EXPECT_EQ(r.brokenBetween(3, 600), 0);
    EXPECT_LE(r.changes.size(), 5u + 2 * 10);
}

// 开流从多少起
TEST(RateControl, StartingPoint)
{
    using L = RateControl::Limits;
    const auto is = [](const L& l, int start, int floor, bool limit) { return l.startKbps == start && l.floorKbps == floor && l.startIsLimit == limit; };
    EXPECT_TRUE(is(L::startingAt(80'000, 60, {}, false), 40'000, 2'000, false));                // 没见过
    EXPECT_TRUE(is(L::startingAt(15'000, 60, {}, false), 15'000, 2'000, false));                // 画质选得比 40 低
    EXPECT_TRUE(is(L::startingAt(80'000, 60, {47'000, true}, false), 47'000, 2'000, true));     // 上次稳在 47
    EXPECT_TRUE(is(L::startingAt(30'000, 60, {47'000, true}, false), 30'000, 2'000, false));    // 这次画质低于线路：不算碰到上限，不会把 30 记成线路上限
    EXPECT_TRUE(is(L::startingAt(80'000, 60, {80'000, false}, false), 80'000, 2'000, false));   // 上次一直满码率
    EXPECT_TRUE(is(L::startingAt(80'000, 60, {20'000, false}, false), 40'000, 2'000, false));   // 上次画质就选了 20，说明不了线路
    EXPECT_TRUE(is(L::startingAt(1'000, 60, {}, false), 1'000, 1'000, false));                  // 谈得比下限还低：上下限不能反过来
    EXPECT_TRUE(is(L::startingAt(80'000, 60, {47'000, true}, true), 47'000, 2'000, true));      // 改一次顿一下的也照上次量到的线路上限起
}

TEST(RateControl, WhatIsWorthRemembering)
{
    using S = RateControl::Stable;
    EXPECT_TRUE((S {80'000, false}.replaces({}, 80'000)));
    EXPECT_TRUE((S {45'000, true}.replaces({80'000, false}, 80'000)));   // 线路变窄了
    EXPECT_TRUE((S {80'000, false}.replaces({45'000, true}, 80'000)));   // 线路变宽了
    EXPECT_FALSE((S {}.replaces({45'000, true}, 80'000)));               // 这次没稳过
    EXPECT_FALSE((S {20'000, false}.replaces({45'000, true}, 20'000)));  // 画质临时选了 20
    EXPECT_FALSE((S {50'000, false}.replaces({45'000, true}, 80'000)));  // 正试着往上升时断开
    EXPECT_TRUE((S {60'000, false}.replaces({24'000, true}, 80'000)));   // 上次赶上线路不好记低了：不留着，不然几分钟的连接每次都从 24 起
}

int main(int argc, char** argv)
{
    testing::InitGoogleTest(&argc, argv);
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        g_trace |= arg == "--trace";
        if (arg.rfind("--traces=", 0) == 0) {
            g_traces = arg.substr(9);
        }
    }
    return RUN_ALL_TESTS();
}
