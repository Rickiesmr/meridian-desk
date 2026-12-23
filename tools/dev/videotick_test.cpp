// T-R045-2：收包线程里的计数（moonlight 补丁 video-ticks，R-045 自动码率的输入）。
// 按 Sunshine 的布局造 RTP / NV_VIDEO 包和真的冗余包，经上游的 RtpvAddPacket 走一遍，再看回调里的数对不对。
// 时钟由测试给（PltGetMicroseconds 换成假的），所以不真等。由 tools/dev/videotick_test.py 编译运行。
extern "C" {
#include "Limelight-internal.h"

#include <rs.h>
}
#include "meridiandesk_common.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <thread>
#include <vector>

namespace {
uint64_t g_nowUs = 0;
int g_decoded = 0;  // 交给解码的包数（拼成的帧才交）
}  // namespace

// RtpVideoQueue.c 要的上游全局量和函数，测试里给最小的替身
extern "C" {
int AppVersionQuad[4] = {7, 1, 431, -1};  // 第四段为负：Sunshine
STREAM_CONFIGURATION StreamConfig;
CONNECTION_LISTENER_CALLBACKS ListenerCallbacks;
uint64_t PltGetMicroseconds(void) { return g_nowUs; }
void PltLockMutex(PLT_MUTEX* m) { AcquireSRWLockExclusive(m); }
void PltUnlockMutex(PLT_MUTEX* m) { ReleaseSRWLockExclusive(m); }
bool isReferenceFrameInvalidationEnabled(void) { return true; }
void connectionSawFrame(uint32_t) {}
void connectionSendFrameFecStatus(PSS_FRAME_FEC_STATUS) {}
void notifyFrameLost(unsigned int, bool) {}
void queueRtpPacket(PRTPV_QUEUE_ENTRY entry)
{
    ++g_decoded;
    free(entry->packet);
}
}

namespace {

constexpr int kPacketSize = 1024;  // 组网隧道里的包大小（session.cpp）
constexpr int kBlock = kPacketSize + MAX_RTP_HEADER_SIZE;
constexpr int kLatency = 50;  // 采集到发出 5 毫秒，单位 0.1 毫秒

using Packet = std::vector<uint8_t>;

struct Sender {
    uint32_t frame = 1;
    uint16_t seq = 0;
    uint32_t captureTicks = 0;  // 90 kHz

    // 一帧切成 blocks 段，每段 data 个数据包加 20% 冗余（至少 2 个，和客户端要求的下限一致）
    std::vector<Packet> next(int data, int blocks = 1, int latency = kLatency)
    {
        std::vector<Packet> out;
        const int parity = std::max((data * 20 + 99) / 100, 2);
        const int percent = 100 * parity / data;
        for (int b = 0; b < blocks; ++b) {
            std::vector<Packet> shards(data + parity, Packet(kBlock));
            std::vector<uint8_t*> raw;
            for (auto& s : shards) {
                raw.push_back(s.data());
            }
            const auto nv = [](Packet& p) { return reinterpret_cast<PNV_VIDEO_PACKET>(p.data() + sizeof(RTP_PACKET) + 4); };
            for (int i = 0; i < data; ++i) {
                nv(shards[i])->flags = FLAG_CONTAINS_PIC_DATA | (i == 0 ? FLAG_SOF : 0) | (i == data - 1 ? FLAG_EOF : 0);
                std::memset(nv(shards[i]) + 1, i + 1, kPacketSize - sizeof(NV_VIDEO_PACKET));
            }
            if (b == 0) {
                auto* header = reinterpret_cast<uint8_t*>(nv(shards[0]) + 1);  // Sunshine 的 8 字节帧头
                header[0] = 0x01;
                header[1] = latency & 0xff;
                header[2] = latency >> 8;
            }
            reed_solomon* rs = reed_solomon_new(data, parity);
            reed_solomon_encode(rs, raw.data(), data + parity, kBlock);
            reed_solomon_release(rs);
            for (int i = 0; i < data + parity; ++i) {
                auto* rtp = reinterpret_cast<PRTP_PACKET>(shards[i].data());
                rtp->header = 0x80 | FLAG_EXTENSION;
                rtp->sequenceNumber = seq++;  // VideoStream.c 交进来时已经是本机字节序
                rtp->timestamp = captureTicks;
                nv(shards[i])->frameIndex = frame;
                nv(shards[i])->multiFecBlocks = (b << 4) | ((blocks - 1) << 6);
                nv(shards[i])->fecInfo = i << 12 | data << 22 | percent << 4;
                out.push_back(shards[i]);
            }
        }
        ++frame;
        return out;
    }
};

struct VideoTick: testing::Test {
    RTP_VIDEO_QUEUE queue;
    std::vector<MD_VIDEO_TICK> ticks;
    uint64_t fed = 0;
    bool encrypted = false;

    void SetUp() override
    {
        StreamConfig.packetSize = kPacketSize;
        g_nowUs = 1'000'000;
        RtpvInitializeQueue(&queue);
        MdSetVideoTickCallback([](const MD_VIDEO_TICK* t, void* c) { static_cast<VideoTick*>(c)->ticks.push_back(*t); }, this);
    }

    void TearDown() override
    {
        MdSetVideoTickCallback(nullptr, nullptr);
        RtpvCleanupQueue(&queue);
    }

    void feed(const Packet& p)
    {
        // 和 VideoStream.c 一样：加密时先按帧号扔掉已经拼完的帧的包，不解密
        const auto* nv = reinterpret_cast<const NV_VIDEO_PACKET*>(p.data() + sizeof(RTP_PACKET) + 4);
        if (encrypted && nv->frameIndex < RtpvGetCurrentFrameNumber(&queue)) {
            return;
        }
        // 包后面跟着队列项，收进去了就归队列管
        auto* buffer = static_cast<uint8_t*>(malloc(kBlock + sizeof(RTPV_QUEUE_ENTRY)));
        std::memcpy(buffer, p.data(), p.size());
        fed += p.size();
        if (RtpvAddPacket(&queue, reinterpret_cast<PRTP_PACKET>(buffer), static_cast<int>(p.size()),
                          reinterpret_cast<PRTPV_QUEUE_ENTRY>(buffer + kBlock)) != RTPF_RET_QUEUED) {
            free(buffer);
        }
    }

    void feed(const std::vector<Packet>& packets)
    {
        for (const auto& p : packets) {
            feed(p);
        }
    }

    // 再过 50 毫秒来一帧完整的小帧（1 个数据包 + 2 个冗余），第一个包就把前面的数带出来
    MD_VIDEO_TICK flush(Sender& s)
    {
        g_nowUs += 50'000;
        feed(s.next(1));
        EXPECT_FALSE(ticks.empty());
        return ticks.empty() ? MD_VIDEO_TICK {} : ticks.back();
    }
};

}  // namespace

TEST_F(VideoTick, CleanLineCountsEveryPacketAndFrame)
{
    Sender s;
    for (int i = 0; i < 60; ++i) {
        feed(s.next(20));  // 20 个数据包 + 4 个冗余
        g_nowUs += 16'667;
        s.captureTicks += 1500;
    }
    const uint64_t bytes = fed;
    const auto t = flush(s);
    EXPECT_EQ(t.packetsExpected, 60u * 24 + 1);
    EXPECT_EQ(t.packetsReceived, 60u * 24 + 1);
    EXPECT_EQ(t.bytesReceived, bytes + kBlock);
    EXPECT_EQ(t.framesSeen, 61u);
    EXPECT_EQ(t.framesBroken, 0u);
    EXPECT_EQ(t.framesRepaired, 0u);
    EXPECT_EQ(t.nowUs, g_nowUs);
    // 1 秒里的拍数：每 50 毫秒最多一次
    EXPECT_GE(ticks.size(), 15u);
    EXPECT_LE(ticks.size(), 21u);
}

// 连接码经公网地址直连时画面是加密的：好好到了的冗余包不能数成丢包（2026-12-22 审查时发现，会把好线路一路降到底）
TEST_F(VideoTick, EncryptedStreamHasNoPhantomLoss)
{
    encrypted = true;
    Sender s;
    for (int i = 0; i < 60; ++i) {
        feed(s.next(20));
        g_nowUs += 16'667;
        s.captureTicks += 1500;
    }
    const auto t = flush(s);
    EXPECT_EQ(t.packetsExpected, t.packetsReceived);
    EXPECT_EQ(t.framesBroken, 0u);
}

TEST_F(VideoTick, LostPacketsRepairedFramesAndBrokenFramesAreToldApart)
{
    Sender s;
    feed(s.next(20));
    auto f = s.next(20);
    f.erase(f.begin() + 3, f.begin() + 6);  // 丢 3 个，4 个冗余补得回来
    feed(f);
    f = s.next(20);
    f.erase(f.begin() + 3, f.begin() + 9);  // 丢 6 个，补不回来
    feed(f);
    f = s.next(20);
    f.erase(f.end() - 1);  // 只丢一个冗余包：帧是完整的，不算补回来
    feed(f);
    const auto t = flush(s);
    EXPECT_EQ(t.packetsExpected - t.packetsReceived, 3u + 6 + 1);
    EXPECT_EQ(t.framesSeen, 5u);
    EXPECT_EQ(t.framesRepaired, 1u);
    EXPECT_EQ(t.framesBroken, 1u);
}

TEST_F(VideoTick, FramesNobodySawCountAsBroken)
{
    Sender s;
    feed(s.next(20));
    s.next(20);
    s.next(20);
    s.next(20);  // 三帧一个包都没到
    feed(s.next(20));
    const auto t = flush(s);
    EXPECT_EQ(t.packetsExpected - t.packetsReceived, 3u * 24);
    EXPECT_EQ(t.framesSeen, 6u);
    EXPECT_EQ(t.framesBroken, 3u);
}

TEST_F(VideoTick, ReorderedAndLatePacketsAreNotLoss)
{
    Sender s;
    feed(s.next(20));
    auto f = s.next(20);
    std::swap(f[2], f[9]);
    std::reverse(f.begin() + 12, f.begin() + 18);
    feed(f);
    auto a = s.next(20);
    auto b = s.next(20);
    const std::vector<Packet> late(a.begin() + 10, a.begin() + 20);  // 十个包拖到下一帧之后才到：那帧废了，但线路没丢包
    a.erase(a.begin() + 10, a.begin() + 20);
    feed(a);
    feed(b);
    feed(late);
    const auto t = flush(s);
    EXPECT_EQ(t.packetsExpected, t.packetsReceived);
    EXPECT_EQ(t.framesBroken, 1u);
    EXPECT_EQ(t.framesSeen, 5u);
}

TEST_F(VideoTick, SequenceNumbersWrapAround)
{
    Sender s;
    s.seq = 65'500;  // 第二帧里从 65535 绕回 0
    for (int i = 0; i < 10; ++i) {
        auto f = s.next(20);
        if (i == 1) {
            f.erase(f.begin() + 11, f.begin() + 13);  // 正好把 65535 和 0 丢掉
        }
        feed(f);
    }
    auto t = flush(s);
    EXPECT_EQ(t.packetsExpected, 10u * 24 + 1);
    EXPECT_EQ(t.packetsReceived, 10u * 24 - 2 + 1);
    // 断了很久：丢的包数超过 16 位序号的一半，按帧号认得出是往前走，不会当成迟到的旧包
    for (int i = 0; i < 1500; ++i) {
        s.frame++;
        s.seq += 24;  // 36000 个包
    }
    feed(s.next(20));
    t = flush(s);
    EXPECT_EQ(t.packetsExpected - t.packetsReceived, 2u + 36'000);
    // 坏帧数这时不看：上游拿 16 位序号比先后，丢了一半序号以上就把新包当旧包拒收，要等序号绕过来（上游的限制）
}

TEST_F(VideoTick, TicksKeepComingWhenEveryFrameIsBroken)
{
    Sender s;
    feed(s.next(20));
    const size_t before = ticks.size();
    const int decoded = g_decoded;
    for (int i = 0; i < 120; ++i) {  // 2 秒，每帧只到一半
        auto f = s.next(100);
        f.resize(f.size() / 2);
        feed(f);
        g_nowUs += 16'667;
        s.captureTicks += 1500;
    }
    EXPECT_EQ(g_decoded, decoded);  // 一帧都没有交给解码
    EXPECT_GE(ticks.size() - before, 30u);
    const auto t = ticks.back();
    EXPECT_NEAR(1.0 - double(t.packetsReceived) / t.packetsExpected, 0.5, 0.02);
    EXPECT_GE(t.framesBroken, 110u);
}

TEST_F(VideoTick, FramesOfSeveralFecBlocks)
{
    Sender s;
    auto f = s.next(50, 4);
    f.erase(f.begin() + 5);   // 第 1 段丢 1 个
    f.erase(f.begin() + 70);  // 第 2 段丢 1 个：一帧里补了两段，只算一帧
    feed(f);
    f = s.next(50, 4);
    f.erase(f.begin() + 60, f.begin() + 90);  // 第 2 段丢一半：这帧废了
    feed(f);
    const auto t = flush(s);
    EXPECT_EQ(t.packetsExpected - t.packetsReceived, 32u);
    EXPECT_EQ(t.framesSeen, 3u);
    EXPECT_EQ(t.framesRepaired, 1u);
    EXPECT_EQ(t.framesBroken, 1u);
}

TEST_F(VideoTick, QueueDelayIsMeasuredAgainstTheFastestRecentFrame)
{
    Sender s;
    s.captureTicks = 0xffffffffu - 45'000;  // 半秒后时间戳绕回 0
    uint64_t line = 20'000;                 // 路上固定 20 毫秒：量不出来也不该算进去
    const auto frame = [&](int latency = kLatency) {
        const uint64_t captured = g_nowUs;
        g_nowUs = captured + latency * 100 + line;  // 采集 + 编码 + 路上
        feed(s.next(20, 1, latency));
        g_nowUs = captured + 16'667;
        s.captureTicks += 1500;
    };
    for (int i = 0; i < 60; ++i) {
        frame();
    }
    EXPECT_NEAR(ticks.back().queueDelayMs, 0, 1);
    for (int i = 0; i < 12; ++i) {
        line += 5'000;  // 每帧多排 5 毫秒
        frame();
    }
    EXPECT_GE(ticks.back().queueDelayMs, 45);  // 最后一拍可能是两三帧以前的
    EXPECT_LE(ticks.back().queueDelayMs, 60);
    // 被控端编码慢了 30 毫秒不是排队：帧头里写着编码花了多久
    line = 20'000;
    for (int i = 0; i < 6; ++i) {
        frame(kLatency + 300);
    }
    EXPECT_NEAR(ticks.back().queueDelayMs, 0, 1);
    // 换了一条慢 60 毫秒的路：10 秒内认作新的起点，不会一直当成排队
    line = 80'000;
    for (int i = 0; i < 60; ++i) {
        frame();
    }
    EXPECT_NEAR(ticks.back().queueDelayMs, 60, 2);
    for (int i = 0; i < 660; ++i) {
        frame();
    }
    EXPECT_NEAR(ticks.back().queueDelayMs, 0, 1);
}

TEST_F(VideoTick, HostWithoutCaptureTimeSaysSo)
{
    Sender s;
    for (int i = 0; i < 60; ++i) {
        feed(s.next(20, 1, 0));  // 旧版本的 Mac 被控：帧头里的延迟是 0，时间戳是上一帧发完的时刻，不能当采集时刻用
        g_nowUs += 16'667;
        s.captureTicks += 1500;
    }
    EXPECT_EQ(ticks.back().queueDelayMs, -1);
}

TEST_F(VideoTick, NoCallbackAfterItIsRemovedAndCountersRestartWithTheStream)
{
    Sender s;
    feed(s.next(20));
    flush(s);
    MdSetVideoTickCallback(nullptr, nullptr);
    const size_t before = ticks.size();
    g_nowUs += 1'000'000;
    feed(s.next(20));
    EXPECT_EQ(ticks.size(), before);

    RtpvCleanupQueue(&queue);
    RtpvInitializeQueue(&queue);  // 调画质、重连：新的一次开流
    MdSetVideoTickCallback([](const MD_VIDEO_TICK* t, void* c) { static_cast<VideoTick*>(c)->ticks.push_back(*t); }, this);
    Sender again;
    again.seq = 5'000;
    feed(again.next(20));
    const auto t = flush(again);
    EXPECT_EQ(t.packetsExpected, 25u);
    EXPECT_EQ(t.packetsReceived, 25u);
    EXPECT_EQ(t.framesSeen, 2u);
}

TEST_F(VideoTick, RemovingTheCallbackWaitsForTheOneThatIsRunning)
{
    // 会话结束时先取消回调再放掉接它的对象：取消返回以后收包线程还在跑也不能再碰它
    struct Receiver {
        std::atomic<bool> entered {false}, gone {false}, late {false};
    } r;
    MdSetVideoTickCallback([](const MD_VIDEO_TICK*, void* c) {
        auto* me = static_cast<Receiver*>(c);
        me->entered = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));  // 取消就赶在这中间
        me->late = me->gone.load();
    }, &r);
    std::thread net([&] {
        Sender s;
        while (!r.entered) {
            g_nowUs += 50'000;  // 每帧都触发一拍
            feed(s.next(1));
        }
    });
    while (!r.entered) {
        std::this_thread::yield();
    }
    MdSetVideoTickCallback(nullptr, nullptr);
    r.gone = true;
    net.join();
    EXPECT_FALSE(r.late);
}
