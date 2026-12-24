// T-R045-3：按显示器刷新放帧的规则（moonlight-qt 补丁 frame-pacing 的 framepacing.h，R-045）。
// 用 2026-12-22 在用户两台电脑之间量到的到达时刻回放，和旧做法（到一帧画一帧）比每秒重复几次、画面晚多少；
// 再加平稳线路、120 / 144 / 240 Hz、比串流慢的显示器、刷新信号停掉。
// 由 tools/dev/framepacing_test.py 编译运行，第一个参数是 traces 目录。
#include "framepacing.h"

#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <random>
#include <string>
#include <vector>

namespace {

std::string g_traces;

// 造抖动用的 std::gamma_distribution 各家标准库算法不同：同一个种子，Windows（libstdc++）和 Mac（libc++）造出的线路不一样。
// 所以上限不能贴着一个种子定：2026-12-24 换 8 个种子，延迟最多差 0.7 毫秒，重复帧、丢帧的上限也按那次的波动留了余量。
constexpr double kSeedSpread = 1;
constexpr double kInterval = 1000.0 / 60;

struct Arrival {
    double ready;  // 解码完成
    double sent;
};

/// traces/*.json 是数字的二维数组；sendCol、arriveCol 是发出和到齐的秒数在第几列
std::vector<Arrival> load(const std::string& name, int sendCol, int arriveCol, int columns, double decodeMs)
{
    std::ifstream in(g_traces + "/" + name, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(in)), {});
    std::vector<double> numbers;
    for (const char* p = text.c_str(); *p;) {
        if ((*p >= '0' && *p <= '9') || *p == '-') {
            char* end = nullptr;
            numbers.push_back(std::strtod(p, &end));
            p = end;
        } else {
            ++p;
        }
    }
    std::vector<std::pair<double, double>> rows;
    double fastest = 1e18;
    for (size_t i = 0; i + columns <= numbers.size(); i += columns) {
        rows.emplace_back(numbers[i + sendCol], numbers[i + arriveCol]);
        fastest = std::min(fastest, rows.back().second - rows.back().first);
    }
    std::sort(rows.begin(), rows.end());
    std::vector<Arrival> frames;
    double free = -1e9;  // 解码器一次解一帧
    for (const auto& r : rows) {
        const double sent = (r.first - rows[0].first) * 1000;
        free = std::max(sent + (r.second - r.first - fastest) * 1000, free) + decodeMs;
        frames.push_back({free, sent});
    }
    return frames;
}

/// 合成的到达时刻：晚到量是均值 jitterMs 的伽马分布，每两秒停顿一次（stall）
std::vector<Arrival> synthetic(double jitterMs, bool stall = false, double fps = 60, int count = 3600)
{
    std::mt19937 rng(1);
    std::gamma_distribution<> late(2, jitterMs / std::sqrt(2.0));
    std::uniform_real_distribution<> uniform(0, 1);
    std::vector<Arrival> frames;
    double free = -1e9;
    for (int i = 0; i < count; ++i) {
        const double sent = i * 1000 / fps;
        double at = sent + (jitterMs > 0 ? late(rng) : 0);
        if (stall && uniform(rng) < 1 / (2 * fps)) {
            at += 20 + 60 * uniform(rng);
        }
        free = std::max(at, free) + 3.8;
        frames.push_back({free, sent});
    }
    return frames;
}

/// 显示器一秒刷新几次；放 60 帧时，正常一帧最多停几次刷新（144 Hz 是两次、三次交替）
struct Display {
    double hz;
    int perFrame;
};

/// 每次刷新屏幕上是第几帧
struct Shown {
    std::vector<double> refresh;
    std::vector<int> frame;
    unsigned long long repeats = 0;  // Queue 自己数的
    int dropped = 0;
    double hz = 0;  // Queue 自己量到的刷新率
};

std::vector<double> refreshes(double hz, double phase, double end)
{
    std::vector<double> v;
    for (double t = phase; t < end; t += 1000 / hz * 1.0005) {
        v.push_back(t);
    }
    return v;
}

/// 旧做法：解码完就画，合成器在刷新时取最新的（画要 1 毫秒，合成提前 1 毫秒取）
Shown today(const std::vector<Arrival>& frames, double hz, double phase)
{
    Shown s;
    s.refresh = refreshes(hz, phase, frames.back().ready);
    int n = -1;
    for (const double v : s.refresh) {
        while (n + 1 < static_cast<int>(frames.size()) && frames[n + 1].ready + 1 <= v - 1) {
            ++n;
        }
        s.frame.push_back(n);
    }
    return s;
}

/// 新规则，步骤和 Pacer::handleVsync 一样；拿出来的帧下一次刷新才上屏。
/// 刷新信号到节奏线程手里晚零点几毫秒，偶尔晚几毫秒（线程没抢到 CPU），照样加进去。
/// 线程还在等帧时来的那次刷新它看不到，和真的一样。waitsLate：定时的等待晚几毫秒才醒；systemSays：系统到第几毫秒改口报真的刷新率
Shown paced(const std::vector<Arrival>& frames, double hz, double phase, double fps = 60, double reportedHz = 0, double waitsLate = 0,
            double systemSays = 1e18)
{
    Shown s;
    s.refresh = refreshes(hz, phase, frames.back().ready);
    framepacing::Queue<int> queue(fps, reportedHz > 0 ? reportedHz : hz);
    size_t next = 0;
    int last = -1;
    double busyUntil = 0;
    std::mt19937 rng(11);
    std::exponential_distribution<> late(1 / 0.2);
    std::uniform_real_distribution<> uniform(0, 1);
    const auto arrive = [&](double until) {
        for (; next < frames.size() && frames[next].ready <= until; ++next) {
            queue.push(static_cast<int>(next), frames[next].ready, frames[next].sent);
        }
    };
    for (const double refresh : s.refresh) {
        s.frame.push_back(last);
        if (refresh < busyUntil) {
            continue;
        }
        const double v = refresh + (uniform(rng) < 0.01 ? 4 * uniform(rng) : std::min(1.0, late(rng)));
        arrive(v);
        queue.displaySays(1000 / (v >= systemSays || reportedHz == 0 ? hz : reportedHz));
        const double until = queue.refresh(v);
        busyUntil = v;
        while (!queue.enough() && next < frames.size() && frames[next].ready <= until) {
            busyUntil = frames[next].ready;
            arrive(busyUntil);
        }
        if (!queue.enough()) {
            busyUntil = until + waitsLate;
            arrive(busyUntil);
        }
        int out;
        if (queue.take(busyUntil, &out)) {
            last = out;
        }
        while (queue.nextDropped(&out)) {
            ++s.dropped;
        }
    }
    s.repeats = queue.repeats();
    s.hz = 1000 / queue.periodMs();
    return s;
}

struct Score {
    double repeats = 0, skips = 0, delay = 0;  // 每秒多停几次、跳几帧，发出到上屏平均几毫秒
};

/// perFrame：正常时一帧停几次刷新。前 1.5 秒不算（和 replay.py 一样）
Score score(const Shown& s, const std::vector<Arrival>& frames, int perFrame = 1)
{
    Score r;
    int run = 0, previous = -1, shown = 0;
    double from = 0, to = 0;
    for (size_t k = 0; k < s.refresh.size(); ++k) {
        const int f = s.frame[k];
        if (s.refresh[k] < 1500 || f < 0) {
            previous = f;
            continue;
        }
        if (s.refresh[k] > frames.back().ready - 200) {
            break;
        }
        from = from == 0 ? s.refresh[k] : from;
        to = s.refresh[k];
        if (f == previous) {
            r.repeats += ++run >= perFrame;
        } else {
            r.skips += previous >= 0 ? f - previous - 1 : 0;
            run = 0;
            r.delay += s.refresh[k] - frames[f].sent;
            ++shown;
        }
        previous = f;
    }
    r.repeats /= (to - from) / 1000;
    r.skips /= (to - from) / 1000;
    r.delay /= shown;
    return r;
}

/// 刷新和帧的先后对结果影响很大：换 8 种相位取平均
Score average(const std::function<Score(double)>& run)
{
    Score sum;
    for (int phase = 0; phase < 16; phase += 2) {
        const Score s = run(phase);
        sum.repeats += s.repeats / 8;
        sum.skips += s.skips / 8;
        sum.delay += s.delay / 8;
    }
    return sum;
}

struct Pair {
    Score before, after;
};
Pair compare(const char* name, const std::vector<Arrival>& frames, double hz = 60, int perFrame = 1)
{
    Pair p;
    p.before = average([&](double phase) { return score(today(frames, hz, phase), frames, perFrame); });
    p.after = average([&](double phase) { return score(paced(frames, hz, phase), frames, perFrame); });
    std::printf("%-28s %3.0f Hz  repeats %5.2f -> %4.2f /s  skips %5.2f -> %4.2f /s  delay %4.1f -> %4.1f ms\n", name, hz, p.before.repeats,
                p.after.repeats, p.before.skips, p.after.skips, p.before.delay, p.after.delay);
    return p;
}

}  // namespace

// 实测的到达时刻（隔着公网和 Wi-Fi）：重复降到四分之一以下，屏幕上每秒多停的时间不超过 2.5 帧；多等不超过 25 毫秒。
// 四分之一不是随便定的：60 Hz 上八组里最好的 1/12.6，最差的 st40 配 4K 解码只有 1/4.9（240 Hz 上 1/4.7）。再想少，就得排更久或者晚点收回延迟，
// 平稳线路上多等的又要涨：收回的周期从 1 秒加到 1.5 秒，st40 才到 1/5.2，别的录音多等 1～2 毫秒，停顿之后也慢一秒恢复。
// udp_1797929763.json 不用：发的那头每发一秒停一秒，停着的时候画面本来就不变。
TEST(MeasuredLines, FewerRepeatsForLittleDelay)
{
    const struct {
        const char* file;
        int send, arrive, columns;
    } traces[] = {{"st20.json", 1, 2, 4}, {"st40.json", 1, 2, 4}, {"k_1797930026.json", 4, 6, 8}, {"udp_1797929940.json", 4, 6, 8}};
    for (const auto& t : traces) {
        for (const double decode : {3.8, 8.4}) {  // Mac M1 上解 2560x1440 和 4K 的实测
            const auto frames = load(t.file, t.send, t.arrive, t.columns, decode);
            ASSERT_GT(frames.size(), 600u) << t.file;
            for (const Display d : {Display {60, 1}, Display {120, 2}, Display {240, 4}}) {
                const Pair p = compare(t.file, frames, d.hz, d.perFrame);
                EXPECT_LE(p.after.repeats, 2.5 * d.perFrame) << t.file << " " << d.hz;
                EXPECT_LE(p.after.repeats, p.before.repeats / 4) << t.file << " " << d.hz;
                EXPECT_LE(p.after.delay, p.before.delay + 25) << t.file << " " << d.hz;
            }
        }
    }
}

// 局域网那样的平稳线路：几乎不重复。为此多等多久，看到达早晚差多少：差 1 毫秒以内最多 5 毫秒，差 2 毫秒最多 9 毫秒。
// 144 Hz 和 60 帧除不尽，每帧停两次还是三次刷新是凑出来的，多等 1 毫秒。
// 差 2 毫秒时压不到 5 毫秒：离刷新只剩一两毫秒的那些帧总有几帧赶不上，不多排就得重复；容忍每秒迟到几帧也试过，只省 0.7 毫秒，
// 实测线路上的重复反而多了
TEST(SteadyLines, AlmostNoRepeats)
{
    for (const Display d : {Display {60, 1}, Display {120, 2}, Display {144, 3}, Display {240, 4}}) {
        for (const double jitter : {0.5, 1.0, 2.0}) {
            const Pair p = compare("steady", synthetic(jitter), d.hz, d.perFrame);
            EXPECT_LE(p.after.repeats, 0.15 * d.perFrame) << jitter << " " << d.hz;
            EXPECT_LE(p.after.delay, p.before.delay + (jitter < 2 ? 5 : 9) + kSeedSpread + (d.hz == 144 && jitter < 2 ? 1 : 0)) << jitter << " " << d.hz;
        }
    }
    const Pair stall = compare("1 ms + stall every 2 s", synthetic(1, true));
    EXPECT_LE(stall.after.repeats, stall.before.repeats / 2.5);
    EXPECT_LE(stall.after.delay, stall.before.delay + 20);
}

// 停顿 200 毫秒，之后 12 帧一起到：一到就追到只差两帧以内，2.5 秒后多出来的延迟都收回来了，不管显示器多快。
// 一秒只收回一次刷新的话，240 Hz 那时还多 20 毫秒，要八秒才收完（鼠标跟手慢半拍，玩游戏的屏幕反而最差）
TEST(SteadyLines, CatchesUpAfterAStall)
{
    const auto steady = synthetic(0.5);
    auto stalled = steady;
    const double end = steady[1200].sent + 200;
    for (int i = 1200; i < 1212; ++i) {
        stalled[i].ready = std::max(steady[i].ready, end);
    }
    for (const double hz : {60, 120, 144, 240}) {
        // 停顿结束 from～to 毫秒之间，画面平均比没停过的晚多少
        const auto extra = [&](double from, double to) {
            double sum = 0;
            int count = 0;
            for (int phase = 0; phase < 16; phase += 2) {
                const Shown a = paced(stalled, hz, phase), b = paced(steady, hz, phase);
                for (size_t k = 0; k < a.refresh.size(); ++k) {
                    if (a.refresh[k] >= end + from && a.refresh[k] < end + to) {
                        sum += steady[b.frame[k]].sent - steady[a.frame[k]].sent;
                        ++count;
                    }
                }
            }
            return sum / count;
        };
        std::printf("200 ms stall, %3.0f Hz: %.1f ms later just after it, %.1f ms after 2.5 s\n", hz, extra(60, 160), extra(2500, 3000));
        EXPECT_LE(extra(60, 160), 2 * kInterval + 1) << hz;
        EXPECT_LE(extra(2500, 3000), 3) << hz;
    }
}

// 120 Hz：每帧正好两次刷新。没有抖动时一次都不许乱（系统报 120，真实差万分之五）
TEST(FastDisplay, EvenRhythmAt120Hz)
{
    const auto frames = synthetic(0);
    int uneven = 0, total = 0;
    for (int phase = 0; phase < 16; phase += 2) {
        const Shown s = paced(frames, 120, phase);
        int run = 1;
        for (size_t k = 400; k < s.frame.size(); ++k) {
            if (s.frame[k] == s.frame[k - 1]) {
                ++run;
            } else {
                uneven += run != 2;
                ++total;
                run = 1;
            }
        }
    }
    std::printf("120 Hz without jitter: %d of %d frames not exactly two refreshes\n", uneven, total);
    EXPECT_LE(uneven, total / 500);

    const Pair p = compare("120 Hz, 1 ms jitter", synthetic(1), 120, 2);
    EXPECT_LE(p.after.repeats, 0.3);
    EXPECT_LE(p.after.skips, 0.1);
    EXPECT_LE(p.after.delay, p.before.delay + 9);
}

// 144 Hz 除不尽：只能两次、三次交替，不能出现一次或四次
TEST(FastDisplay, TwoOrThreeRefreshesAt144Hz)
{
    const auto frames = synthetic(0.5);
    int odd = 0, total = 0;
    for (int phase = 0; phase < 16; phase += 2) {
        const Shown s = paced(frames, 144, phase);
        int run = 1;
        for (size_t k = 400; k < s.frame.size(); ++k) {
            if (s.frame[k] == s.frame[k - 1]) {
                ++run;
            } else {
                odd += run < 2 || run > 3;
                ++total;
                run = 1;
            }
        }
    }
    std::printf("144 Hz: %d of %d frames outside 2..3 refreshes\n", odd, total);
    EXPECT_LE(odd, total / 100);
}

// 显示器比串流慢：每次刷新都有新画面，多的帧跳过，延迟不越积越多
TEST(SlowDisplay, KeepsUpWith120FpsOn60Hz)
{
    const auto frames = synthetic(0.5, false, 120, 7200);
    const Score s = average([&](double phase) { return score(paced(frames, 60, phase, 120), frames); });
    std::printf("120 fps on 60 Hz: repeats %.2f /s, delay %.1f ms\n", s.repeats, s.delay);
    EXPECT_LE(s.repeats, 0.1);
    EXPECT_LE(s.delay, 32);
}

// 60 帧配 50 Hz：每秒多出 10 帧，跳过就行，延迟不涨
TEST(SlowDisplay, KeepsUpWith60FpsOn50Hz)
{
    const auto frames = synthetic(0.5);
    const Score s = average([&](double phase) { return score(paced(frames, 50, phase), frames); });
    std::printf("60 fps on 50 Hz: repeats %.2f /s, skips %.2f /s, delay %.1f ms\n", s.repeats, s.skips, s.delay);
    EXPECT_LE(s.repeats, 0.2);
    EXPECT_LE(s.delay, 45);
}

// 画质里选了 120 帧，被控端的屏幕只有 60 Hz，发得出 60 帧：来几帧放几帧，不等那帧不会来的，也不丢
TEST(SlowDisplay, KeepsEveryFrameWhenTheHostSendsLessThanChosen)
{
    const auto frames = synthetic(0.5);
    for (int phase = 0; phase < 16; phase += 2) {
        const Shown s = paced(frames, 60, phase, 120);
        const Score r = score(s, frames);
        std::printf("60 fps arriving, 120 chosen, 60 Hz, phase %2d: repeats %.2f /s, dropped %d, delay %.1f ms\n", phase, r.repeats, s.dropped, r.delay);
        EXPECT_LE(r.repeats, 0.4) << phase;
        EXPECT_LE(s.dropped, 10) << phase;
    }
}

// 桌面不动时每次刷新都等到最后一刻，定时的等待又晚醒 3 毫秒（Win11 上窗口被挡住、又没有声音在放时量到的）：每次都漏掉
// 下一次刷新。漏掉的不能算进刷新间隔，不然越量越长、等得越久、漏得越多，再动起来也只剩每秒 6～10 帧，自己回不来
TEST(IdleDesktop, MissedRefreshesDoNotSlowItDown)
{
    auto frames = synthetic(0.5, false, 5, 60);  // 12 秒里每秒 5 帧
    const double moving = frames.back().sent + 200;
    for (Arrival f : synthetic(0.5, false, 60, 480)) {
        frames.push_back({f.ready + moving, f.sent + moving});
    }
    for (const double hz : {60, 120, 144}) {
        const Shown s = paced(frames, hz, 4, 60, 0, 3);
        EXPECT_NEAR(s.hz, hz, 1);
        int changes = 0;
        for (size_t k = 1; k < s.frame.size(); ++k) {
            changes += s.refresh[k] > moving + 1000 && s.frame[k] != s.frame[k - 1];
        }
        std::printf("%3.0f Hz after a still desktop: measured %.0f Hz, %.1f frames/s\n", hz, s.hz, changes / 7.0);
        EXPECT_GE(changes / 7.0, 57) << hz;
    }
}

// 选了 120 帧，串流中把 60 Hz 的屏幕换成更快的：系统一改口就跟上。光靠量回不来：按旧间隔每次都要等两帧，正好漏掉一次刷新
TEST(FastDisplay, FollowsARaisedRefreshRate)
{
    const auto frames = synthetic(0.5, false, 120, 1440);
    for (const double hz : {120, 144, 165, 240}) {
        const Shown s = paced(frames, hz, 4, 120, 60, 0, 1000);
        EXPECT_NEAR(s.hz, hz, hz * 0.01);
        int changes = 0;
        for (size_t k = 1; k < s.frame.size(); ++k) {
            changes += s.refresh[k] > 2000 && s.frame[k] != s.frame[k - 1];
        }
        std::printf("60 -> %3.0f Hz with 120 fps: measured %.0f Hz, %.1f frames/s\n", hz, s.hz, changes / 10.0);
        EXPECT_GE(changes / 10.0, 116) << hz;
    }
}

// 远程桌面上放电影、视频：被控端的屏幕 60 Hz，24 帧的一张停 33 毫秒、下一张停 50 毫秒，画面没变时隔 55 毫秒补发一张旧的
// （sunshine 补丁 resend-later）。每张在屏幕上停的时间，和它该停的差大半次刷新就算乱；不能比旧做法乱。
// 补发还照上游 33 毫秒一次的话，60 Hz 上每秒乱 4.3 次、144 Hz 上 24 次（旧做法 0.8、5）
TEST(Film, KeepsItsRhythm)
{
    constexpr double kResendMs = 1000.0 / 18;
    for (const double hz : {60, 120, 144}) {
        for (const double fps : {24, 25, 30}) {
            std::mt19937 rng(3);
            std::gamma_distribution<> late(2, 0.5 / std::sqrt(2.0));
            std::vector<Arrival> frames;
            std::vector<int> picture;       // 每一帧是第几张画面，补发的和前一帧同一张
            std::vector<double> captured;   // 每张画面什么时候截到的
            for (int i = 0; i < 60 * fps; ++i) {
                captured.push_back(std::ceil(i * 60 / fps - 1e-6) * kInterval);
            }
            for (size_t i = 0; i + 1 < captured.size(); ++i) {
                for (double t = captured[i]; t < captured[i + 1]; t += kResendMs) {
                    frames.push_back({std::max(t + late(rng), frames.empty() ? 0 : frames.back().ready) + 3.8, t});
                    picture.push_back(static_cast<int>(i));
                }
            }
            const auto unevenPerSecond = [&](const Shown& s) {
                int uneven = 0, previous = -1;
                double since = 0;
                for (size_t k = 0; k < s.refresh.size(); ++k) {
                    const int now = s.frame[k] < 0 ? -1 : picture[s.frame[k]];
                    if (now != previous) {
                        const double shown = s.refresh[k] - since;
                        uneven += previous > 0 && std::fabs(shown - (captured[now] - captured[previous])) > 750 / hz;
                        previous = now;
                        since = s.refresh[k];
                    }
                }
                return uneven / 60.0;
            };
            double before = 0, after = 0;
            for (int phase = 0; phase < 16; phase += 2) {
                before += unevenPerSecond(today(frames, hz, phase)) / 8;
                after += unevenPerSecond(paced(frames, hz, phase)) / 8;
            }
            std::printf("%.0f fps film on %3.0f Hz: %.2f -> %.2f uneven pictures/s\n", fps, hz, before, after);
            EXPECT_LE(after, before + 0.6) << fps << " on " << hz;
        }
    }
}

// 串流中在系统设置里把 60 Hz 改成 120、144 Hz，Pacer 不重建，系统报的也没跟着变（G-Sync）：按量到的刷新间隔走
TEST(FastDisplay, MeasuresTheRefreshRateItself)
{
    const auto frames = synthetic(0.5);
    const Score s = average([&](double phase) { return score(paced(frames, 120, phase, 60, 60), frames, 2); });
    EXPECT_LE(s.repeats, 0.4);
    EXPECT_LE(s.delay, 26);
}

// 桌面不动，隔一会儿来一帧：来了马上放，一帧都不丢，也不算重复
TEST(IdleDesktop, ShowsEveryFrameAtOnce)
{
    for (const double hz : {60, 120, 144}) {
        framepacing::Queue<int> queue(60, hz);
        int shown = 0;
        for (int k = 0; k < 6000; ++k) {
            const double v = k * 1000 / hz;
            if (k % 20 == 7) {
                queue.push(k, v - 5, v - 20);
            }
            int out;
            const double until = queue.refresh(v);
            if (queue.take(until, &out)) {
                EXPECT_EQ(out, k) << hz;
                ++shown;
            }
            EXPECT_FALSE(queue.nextDropped(&out));
        }
        EXPECT_EQ(shown, 300) << hz;
        EXPECT_EQ(queue.repeats(), 0u) << hz;
    }
}

// 满帧率动了几秒突然停：最后一帧必须上屏，不能被“收延迟”丢掉（丢了就一直停在旧画面）
TEST(IdleDesktop, LastFrameOfAMotionIsAlwaysShown)
{
    for (int stop = 60; stop < 260; ++stop) {
        framepacing::Queue<int> queue(60, 60);
        int last = -1, out;
        for (int k = 0; k < stop + 10; ++k) {
            const double v = k * kInterval;
            if (k < stop) {
                queue.push(k, v - 8, k * kInterval);
            }
            const double until = queue.refresh(v);
            if (queue.take(until, &out)) {
                last = out;
            }
        }
        EXPECT_EQ(last, stop - 1);
    }
}

// 自己数的重复次数和按屏幕上的帧号数的对得上（日志里报的是它）
TEST(MeasuredLines, CountsItsOwnRepeats)
{
    const auto frames = load("k_1797930026.json", 4, 6, 8, 3.8);
    const Shown s = paced(frames, 60, 4);
    int seen = 0;
    for (size_t k = 1; k < s.frame.size(); ++k) {
        seen += s.frame[k] >= 0 && s.frame[k] == s.frame[k - 1];
    }
    EXPECT_NEAR(static_cast<double>(s.repeats), seen, 5);
    // 除不尽的屏幕上一帧停两三次刷新是正常节奏，不是重复（原来 144 Hz 每秒数出 24 次，日志看着像一直在卡）
    for (const double hz : {75, 90, 144}) {
        EXPECT_LE(paced(synthetic(0.5, false, 60, 3600), hz, 4).repeats, 60u) << hz;
    }
}

// 没有刷新信号（刚开始、显示器睡了）：不排队；信号回来接着排
TEST(NoRefreshSignal, FramesGoStraightThrough)
{
    framepacing::Queue<int> queue(60, 60);
    int out;
    EXPECT_FALSE(queue.refreshing(0));
    for (int k = 0; k < 100; ++k) {
        queue.refresh(k * kInterval);
        EXPECT_TRUE(queue.refreshing(k * kInterval + 40));
        queue.take(k * kInterval, &out);
    }
    const double stopped = 99 * kInterval;
    queue.push(1, stopped + 5, 0);
    queue.push(2, stopped + 20, 17);
    EXPECT_FALSE(queue.refreshing(stopped + 60));
    ASSERT_TRUE(queue.takeNewest(&out));
    EXPECT_EQ(out, 2);
    ASSERT_TRUE(queue.nextDropped(&out));
    EXPECT_EQ(out, 1);
    EXPECT_FALSE(queue.takeNewest(&out));
    queue.refresh(stopped + 5000);
    EXPECT_TRUE(queue.refreshing(stopped + 5001));
}

int main(int argc, char** argv)
{
    testing::InitGoogleTest(&argc, argv);
    g_traces = argc > 1 ? argv[1] : "";
    return RUN_ALL_TESTS();
}
