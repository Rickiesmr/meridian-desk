// 台架的无界面接收端：用 moonlight 自己的收流库连上去，不解码、不显示，只记每一帧和每一拍的收包情况。
// 自动码率用的是真正的 src/app/session/ratecontrol.*。由 run.py 编译，也由它送到 Mac 上编。
#include <Limelight.h>

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

extern "C" {
#include "meridiandesk_common.h"
}
#include "ratecontrol.h"

using clk = std::chrono::steady_clock;
static clk::time_point t0;
static double now() { return std::chrono::duration<double>(clk::now() - t0).count(); }
static std::mutex out;
static FILE *dumpf = nullptr;
static std::atomic<bool> up {false}, down {false};

static int submit(PDECODE_UNIT u) {
  double t = now();
  if (dumpf) {
    for (PLENTRY e = u->bufferList; e; e = e->next) fwrite(e->data, 1, e->length, dumpf);
  }
  std::lock_guard l(out);
  // 帧：时刻、帧号、是不是关键帧、字节、从第一个包到收齐（毫秒）、被控端给的耗时（0.1 毫秒）
  printf("F,%.4f,%d,%d,%d,%.2f,%d\n", t, u->frameNumber, u->frameType == FRAME_TYPE_IDR, u->fullLength,
         (u->enqueueTimeUs - u->receiveTimeUs) / 1000.0, u->frameHostProcessingLatency);
  return DR_OK;
}
static void logmsg(const char *f, ...) {
  va_list a;
  va_start(a, f);
  std::lock_guard l(out);
  printf("L,%.3f,", now());
  vprintf(f, a);
  va_end(a);
}
static void started() { up = true; }
static void terminated(int e) {
  std::lock_guard l(out);
  printf("X,%.3f,%d\n", now(), e);
  down = true;
}
static void stage(int s, int e) {
  std::lock_guard l(out);
  printf("S,%.3f,%d,%d\n", now(), s, e);
}

static meridiandesk::RateControl *rc = nullptr;
static void tick(const MD_VIDEO_TICK *k, void *) {
  int to = 0;
  if (rc) {
    to = rc->onTick({(std::int64_t) (k->nowUs / 1000), k->packetsExpected, k->packetsReceived, k->bytesReceived, k->framesSeen, k->queueDelayMs});
    if (to) MdSendBitrate((uint32_t) to);
  }
  std::lock_guard l(out);
  printf("T,%.4f,%u,%u,%llu,%u,%u,%u,%d,%d,%d\n", now(), k->packetsExpected, k->packetsReceived, (unsigned long long) k->bytesReceived,
         k->framesSeen, k->framesBroken, k->framesRepaired, k->queueDelayMs, rc ? rc->target() : 0, to);
}

int main(int c, char **v) {
  if (c < 16) return 2;
  t0 = clk::now();
  SERVER_INFORMATION si;
  LiInitializeServerInformation(&si);
  si.address = v[1];
  si.rtspSessionUrl = v[2];
  si.serverInfoAppVersion = v[3];
  si.serverInfoGfeVersion = v[4];
  si.serverCodecModeSupport = atoi(v[5]);
  STREAM_CONFIGURATION sc;
  LiInitializeStreamConfiguration(&sc);
  sc.width = atoi(v[6]), sc.height = atoi(v[7]), sc.fps = atoi(v[8]), sc.bitrate = atoi(v[9]);
  sc.packetSize = 1024, sc.streamingRemotely = STREAM_CFG_REMOTE;  // 和真客户端走组网时一样
  sc.audioConfiguration = AUDIO_CONFIGURATION_STEREO;
  sc.supportedVideoFormats = !strcmp(v[15], "h264") ? VIDEO_FORMAT_H264 : VIDEO_FORMAT_H265;
  sc.clientRefreshRateX100 = 6000;
  sc.colorSpace = COLORSPACE_REC_709, sc.colorRange = COLOR_RANGE_LIMITED;
  sc.encryptionFlags = ENCFLG_AUDIO;
  for (int i = 0; i < 16; ++i) {
    unsigned x;
    sscanf(v[10] + 2 * i, "%2x", &x);
    sc.remoteInputAesKey[i] = (char) x;
  }
  unsigned id = (unsigned) atoi(v[11]);
  sc.remoteInputAesIv[0] = (char) (id >> 24), sc.remoteInputAesIv[1] = (char) (id >> 16);
  sc.remoteInputAesIv[2] = (char) (id >> 8), sc.remoteInputAesIv[3] = (char) id;
  int secs = atoi(v[12]);
  bool automatic = !strcmp(v[13], "auto");
  int start = atoi(v[14]);
  if (c > 16 && v[16][0]) dumpf = fopen(v[16], "wb");

  CONNECTION_LISTENER_CALLBACKS cl;
  LiInitializeConnectionCallbacks(&cl);
  cl.connectionStarted = started, cl.connectionTerminated = terminated, cl.logMessage = logmsg, cl.stageFailed = stage;
  DECODER_RENDERER_CALLBACKS vr;
  LiInitializeVideoCallbacks(&vr);
  vr.submitDecodeUnit = submit;
  // 硬件解码在我们的客户端里都支持参考帧失效；和真客户端在 NVIDIA 上报的能力一致
  vr.capabilities = CAPABILITY_REFERENCE_FRAME_INVALIDATION_HEVC | CAPABILITY_REFERENCE_FRAME_INVALIDATION_AVC;
  int e = LiStartConnection(&si, &sc, &cl, &vr, nullptr, nullptr, 0, nullptr, 0);
  if (e) {
    printf("E,%d\n", e);
    return 3;
  }
  if (automatic) {
    // start：上次记住的线路上限，0 = 没见过这台电脑
    const auto limits = meridiandesk::RateControl::Limits::startingAt(sc.bitrate, sc.fps, {start, start > 0}, MdBitrateChangeStutters());
    printf("L,%.3f,live bitrate support: %d, stutters: %d\n", now(), MdHostHasLiveBitrate(), limits.changeStutters);
    rc = new meridiandesk::RateControl(limits);
    MdSendBitrate((uint32_t) limits.startKbps);
  }
  MdSetVideoTickCallback(tick, nullptr);
  for (int i = 0; i < secs * 20 && !down; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
  MdSetVideoTickCallback(nullptr, nullptr);
  if (rc) printf("L,%.3f,stable %d kbps, limit %d\n", now(), rc->stable().kbps, rc->stable().isLimit);
  LiStopConnection();
  if (dumpf) fclose(dumpf);
  fflush(stdout);
  return 0;
}
