// T-R045-3：真的 Pacer（线程、锁、真实的显示器刷新信号）跑起来看一遍，R-045 补丁 frame-pacing。
// 渲染器是假的，只记哪一帧什么时候交给它画；窗口建了不显示。由 tools/dev/pacer_smoke.py 编译运行（Win）；
// Mac 上手工编同一个文件：窗口没显示时系统不发刷新信号，正好看“没信号就来一帧画一帧”。
#include "streaming/streamutils.h"
#include "streaming/video/ffmpeg-renderers/pacer/framestats.h"
#include "streaming/video/ffmpeg-renderers/pacer/pacer.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

extern "C" {
#include <libavutil/buffer.h>
}

using Clock = std::chrono::steady_clock;

// pacer.cpp 只用到这两个外面的函数，不拉整个 moonlight 进来
extern "C" uint64_t LiGetMicroseconds(void)
{
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
}
int StreamUtils::getDisplayRefreshRate(SDL_Window* window)
{
    SDL_DisplayMode mode;
    return SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(window), &mode) == 0 && mode.refresh_rate > 0 ? mode.refresh_rate : 60;
}

namespace {

int g_live = 0;  // 还没释放的帧：退出时必须是 0
int g_peak = 0;  // 同时没释放的帧最多几张
std::mutex g_lock;

struct Drawn {
    double atMs;
    int frame;
};

class RecordingRenderer : public IFFmpegRenderer {
public:
    RecordingRenderer() : IFFmpegRenderer(RendererType::Unknown) {}
    bool initialize(PDECODER_PARAMETERS) override { return true; }
    bool prepareDecoderContext(AVCodecContext*, AVDictionary**) override { return true; }
    void notifyOverlayUpdated(Overlay::OverlayType) override {}
    void renderFrame(AVFrame* frame) override { drawn.push_back({LiGetMicroseconds() / 1000.0, static_cast<int>(frame->opaque_ref->size) - 1}); }
    std::vector<Drawn> drawn;  // 只在渲染线程写，读之前 Pacer 已经销毁
};

AVFrame* makeFrame(int index, uint32_t rtp)
{
    AVFrame* f = av_frame_alloc();
    {
        std::lock_guard<std::mutex> guard(g_lock);
        g_peak = std::max(g_peak, ++g_live);
    }
    // 帧号借用 opaque_ref 的大小带着走；释放时减计数
    f->opaque_ref = av_buffer_create(static_cast<uint8_t*>(av_malloc(1)), index + 1, [](void*, uint8_t* data) {
        av_free(data);
        std::lock_guard<std::mutex> guard(g_lock);
        --g_live;
    }, nullptr, 0);
    f->pts = rtp;
    f->pkt_dts = LiGetMicroseconds();
    return f;
}

/// 网络停顿 200 毫秒之后 15 帧隔 0.8 毫秒一张张到齐，来八回。返回这期间最多同时占着几张（包括正在交的那一张）
int peakAfterStalls(SDL_Window* window)
{
    RecordingRenderer renderer;
    VIDEO_STATS stats = {};
    Pacer pacer(&renderer, &stats);
    if (!pacer.initialize(window, 60, true)) {
        return -1;
    }
    g_peak = 0;
    for (int i = 0; i < 8 * 15; ++i) {
        if (i % 15 == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
        const uint64_t due = LiGetMicroseconds() + 800;
        while (LiGetMicroseconds() < due) {}  // sleep 最短也要一两毫秒，十五帧就不在同一次刷新里了
        pacer.submitFrame(makeFrame(i, i * 1500));
    }
    return g_peak;
}

}  // namespace

int main(int argc, char** argv)
{
    const double jitterMs = argc > 1 ? atof(argv[1]) : 2;
    const int seconds = argc > 2 ? atoi(argv[2]) : 8;
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::printf("SDL_Init: %s\n", SDL_GetError());
        return 2;
    }
    SDL_Window* window = SDL_CreateWindow("", 0, 0, 64, 64, SDL_WINDOW_HIDDEN);
    int failures = 0;
    const auto check = [&](bool ok, const char* what) {
        std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
        failures += !ok;
    };

    std::vector<double> sent;
    RecordingRenderer renderer;
    VIDEO_STATS stats = {};
    double destroyMs = 0;
    {
        Pacer pacer(&renderer, &stats);
        if (!pacer.initialize(window, 60, true)) {
            return 2;
        }
        std::mt19937 rng(5);
        std::gamma_distribution<> late(2, jitterMs / 1.414);
        const double start = LiGetMicroseconds() / 1000.0 + 50;
        double ready = 0;
        for (int i = 0; i < seconds * 60; ++i) {
            const double at = start + i * 1000.0 / 60;
            ready = std::max(at + late(rng), ready + 1);
            while (LiGetMicroseconds() / 1000.0 < ready) {
                std::this_thread::sleep_for(std::chrono::microseconds(300));
            }
            sent.push_back(at);
            pacer.submitFrame(makeFrame(i, 0xFFFFFFFFu - 90 * 1000 + static_cast<uint32_t>(i * 1500)));  // 第一秒里 32 位时间戳绕回
            SDL_PumpEvents();
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        std::printf("refresh %.2f Hz, repeats %llu, dropped %llu, rendered %llu\n", framepacing::g_Stats.refreshHz.load(),
                    framepacing::g_Stats.repeats.load(), framepacing::g_Stats.dropped.load(), framepacing::g_Stats.rendered.load());
        destroyMs = LiGetMicroseconds() / 1000.0;
    }
    destroyMs = LiGetMicroseconds() / 1000.0 - destroyMs;

    std::vector<double> gaps, delay;
    bool ordered = true;
    for (size_t i = 0; i < renderer.drawn.size(); ++i) {
        delay.push_back(renderer.drawn[i].atMs - sent[renderer.drawn[i].frame]);
        if (i > 0) {
            gaps.push_back(renderer.drawn[i].atMs - renderer.drawn[i - 1].atMs);
            ordered = ordered && renderer.drawn[i].frame > renderer.drawn[i - 1].frame;
        }
    }
    std::sort(gaps.begin(), gaps.end());
    std::sort(delay.begin(), delay.end());
    const bool paced = framepacing::g_Stats.refreshHz > 0;
    std::printf("%s: drawn %zu of %zu, gap median %.2f p99 %.2f max %.2f ms, send to draw median %.1f p99 %.1f ms, destroyed in %.0f ms\n",
                paced ? "paced" : "no refresh signal", renderer.drawn.size(), sent.size(), gaps[gaps.size() / 2], gaps[gaps.size() * 99 / 100],
                gaps.back(), delay[delay.size() / 2], delay[delay.size() * 99 / 100], destroyMs);

    check(ordered, "frames are drawn in order, none twice");
    check(renderer.drawn.back().frame == static_cast<int>(sent.size()) - 1, "the last frame is drawn");
    check(renderer.drawn.size() >= sent.size() * 97 / 100, "at most 3% of the frames are dropped");
    check(delay[delay.size() * 99 / 100] < 60, "no build-up of delay");
    check(destroyMs < 200, "tears down at once");
    check(g_live == 0, "every frame is freed");
    if (paced) {
        check(framepacing::g_Stats.repeats < 2ull * seconds, "fewer than two repeated refreshes per second");
    }

    // 解码器给 Pacer 留了 PACER_MAX_OUTSTANDING_FRAMES 张缓冲；挤掉的帧等到下一次刷新才放时，这里是 12～14 张，AV1 硬解的缓冲就不够了
    const int peak = peakAfterStalls(window);
    std::printf("at most %d frames held after a stall, %d reserved plus the one being submitted\n", peak, PACER_MAX_OUTSTANDING_FRAMES);
    check(peak >= 0 && peak <= PACER_MAX_OUTSTANDING_FRAMES + 1, "a burst does not eat the decoder's surfaces");
    check(g_live == 0, "every frame of the bursts is freed");
    SDL_DestroyWindow(window);
    SDL_Quit();
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures;
}
