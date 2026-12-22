# Client path: receive, decode, pace, show (Windows and macOS)

Path short names used below
- MQ = F:/01_Project/Pr_RemoteControl/upstream/moonlight-qt
- CC = MQ/moonlight-common-c/moonlight-common-c/src
- SUN = F:/01_Project/Pr_RemoteControl/upstream/sunshine
- APP = F:/01_Project/Pr_RemoteControl/src/app

[V] = verified by reading the code, a log or a read-only probe. [C] = computed from verified numbers. [I] = inference, not confirmed.
Nothing in the repo or on any machine was changed. Files written: client.md, sim_pacing.py, sim_pacing.txt (all in this folder).

## 0. What matters most

1. Nothing on either platform evens out arrival times today. A decoded frame is presented at once and the compositor shows
   whichever frame is newest at the next refresh. Two frames inside one refresh = one is never seen; none = the old one is
   shown again. Simulation: 1.5 repeats + 1.5 skips per second at 1 ms jitter, 7 at 4 ms, 14 at 8 ms, 23 at 16 ms, while the
   log would still print 60 fps and 0 % dropped.
2. `framePacing=true` cures that on Windows (one line in our code) for about one extra refresh of delay (+16 to +22 ms at
   1-4 ms jitter). On macOS the same setting does nothing: upstream has no V-sync source there.
3. Big freezes in the logs are whole-link blackouts (0.23 to 1.75 s, every packet missing). The client cannot hide those; it
   can only shorten the tail after the link is back (1-2 frames).
4. The Mac decodes 3840x2160 (8.1-10.4 ms per frame), scales it to at most 2560x1440 real pixels and throws the rest away.
5. The printed numbers mislead: RTT is a snapshot of the last second, "jitter" is something else, fps has a floor of 30
   when the host screen is still. See section 7.

## 1. From the last packet to the screen

### 1.1 Common part (CC, then FFmpegVideoDecoder)

| step | where | wait / queue | how long |
|---|---|---|---|
| host spreads the packets of a frame | SUN/src/stream.cpp:1663-1677, 1773-1790 | 96 packets per ms (80 % of 1 Gbit/s) | 4K frame at the 80 Mbps cap: 158 packets = 1.65 ms [C] |
| slowest link | network | serialisation | same frame 179 kB with WireGuard: 14.3 ms at 100 Mbit/s, 7.2 at 200, 2.9 at 500, 1.4 at 1000 [C] |
| receive thread | VideoStream.c:85-245, recv 137 | blocking recv, no timer; socket buffer 2048 packets (35) | none |
| frame queue | RtpVideoQueue.c:776-805 | complete as soon as enough data+parity packets are in | none; **no reorder timer** (`RTP_QUEUE_DELAY 10`, VideoStream.c:26, is unused) |
| incomplete frame | RtpVideoQueue.c:594-692 | dropped when the first packet of a newer frame arrives | up to 1 frame interval until noticed |
| decode unit queue | VideoDepacketizer.c:63 (15 entries) | FIFO; overflow = flush + key frame request | 0 on a quiet link |
| decoder thread | ffmpeg.cpp:1851-2094 | one frame in, one out; `SDL_Delay(2)` retry while output is not ready (2056) | below |
| Pacer | pacer.cpp:403-419 | no V-sync source: straight into the render queue (max 3) | Windows 0.01 ms, Mac 0.03-0.61 ms measured |

How the 80 Mbps setting splits (SUN/src/rtsp.cpp:1259-1278): x0.8 for FEC, minus audio 192 kbps, minus 500 kbps = 63.3 Mbps for the
encoder [C]. FEC 20 % (SUN/src/config.cpp:819). VPN packet size 1024 (session.cpp:1690-1712) = 1008 picture bytes per packet, about
1132 bytes on the outside with RTP/UDP/IP/WireGuard. Full use of the cap = about 86 Mbit/s on the wire [C].
Consequence [I]: on a 100-200 Mbit/s path the size difference between a small and a big frame alone moves the arrival by up to
7-14 ms. Half the bitrate halves that jitter.

### 1.2 Windows (D3D11VA, V-sync on, normal window)

| step | where | how long |
|---|---|---|
| decode submit | ffmpeg.cpp:2030-2033 | 0.24-0.35 ms measured. CPU time only: D3D11 decode runs on the GPU afterwards, so the real decode time is not measured [I] |
| draw + present | d3d11va.cpp:785-827 `Present(0, 0)` | 0.15-0.22 ms measured, CPU time only |
| swap chain | d3d11va.cpp:551-577, flip-discard, 5 buffers | does not block; a newer frame replaces the waiting one |
| compositor | DWM | wait for next composition 0-16.7 ms (8.3 average), then shown at the following refresh in a normal window [I] |

d3d11va.cpp:795-798
```cpp
// Otherwise, we'll submit as fast as possible and DWM will discard excess
// frames for us. If frame pacing is also enabled or we're in full-screen,
// our Vsync source will keep us in sync with VBlank.
flags = 0;
```
Microsoft documents SyncInterval 0 on the flip model as "discard this frame if a newer frame is queued"
(learn.microsoft.com, IDXGISwapChain::Present). A discarded frame is counted nowhere in our stats.

Forced pacing exists only for exclusive full screen (d3d11va.cpp:1488-1494). We set `WM_WINDOWED` (sessionmodel.cpp:374) and the
full-screen button then uses FULLSCREEN_DESKTOP (session.cpp:899-930), so forced pacing never applies to us.

### 1.3 macOS ("Vulkan (libplacebo)", V-sync off)

| step | where | how long |
|---|---|---|
| decode | FFmpeg videotoolbox hwaccel, synchronous (decode call, then wait for the frame) | 8.1-10.4 ms measured at 4K; includes waiting for the previous frame |
| wait for a drawable | plvk.cpp:888-947 `waitToRender`: `pl_swapchain_swap_buffers`, `pl_swapchain_start_frame`, then an empty draw so MoltenVK fetches the drawable here | near 0 today, see below |
| draw | plvk.cpp:959-1133 | 0.61-0.81 ms measured |
| present mode | plvk.cpp:497-532 Immediate; double buffered 534-537 | log: "Using Immediate present mode with V-Sync disabled" |
| compositor | WindowServer | next composition 0-16.7 ms, then scan-out [I] |

Does the Mac wait for a free drawable today? If one drawable were freed per refresh, the frame queue delay in the log would be 6.6-19 ms
at 60 fps and 0.19-2.4 ms at 40 fps (simulation, `queue_check()`); the log says 0.61 ms and 0.03-0.05 ms. So it behaves like Windows:
newest frame wins [I, backed by numbers]. "Switching to triple-buffered swapchain" (plvk.cpp:1103-1117) never appears in any log [V].

## 2. Frame pacing

### 2.1 What `framePacing=true` changes

session.cpp:2246-2263
```cpp
int displayHz = StreamUtils::getDisplayRefreshRate(m_Window);
bool enableVsync = m_Preferences->enableVsync;
if (displayHz + 5 < m_StreamConfig.fps) { ... enableVsync = false; }
chooseDecoder(..., enableVsync, enableVsync && m_Preferences->framePacing, ...)
```
- Needs V-sync. Our Mac client sets `enableVsync=false` (sessionmodel.cpp:398-404), so pacing can never be on there.
- `Pacer::initialize` (pacer.cpp:262-325) creates a V-sync source only on Windows (`DxVsyncSource`) and Wayland. Comment 295-298:
  other platforms render immediately. On macOS the only effect of the flag is a CVDisplayLink wait in the old AVSampleBuffer renderer
  (vt_avsamplelayer.mm:182-193, 392-396).
- "Frame pacing disabled: target 60 Hz with 60 FPS stream" is the plain else branch (pacer.cpp:310-314): the option is off. It is not a refusal.
- Default is off (streamingpreferences.cpp:140); our code never sets it (grep over src/: only `enableVsync` is touched).

With it on, on Windows: a thread waits on `D3DKMTWaitForVerticalBlankEvent` for the monitor the window is on (dxvsyncsource.cpp:75-146) and calls
`handleVsync` (pacer.cpp:201-260) at every refresh: take exactly one frame, the oldest; if none is there wait up to 13 ms for one; keep up to 3
queued frames, and drop down to 1 only if the queue was above 1 for a whole 500 ms. Present(0) stays the same.
Consequence: any burst leaves one frame in the queue, and a queue of 1 is never trimmed. So it settles at one refresh of extra delay, more after bursts.

### 2.2 Simulation (sim_pacing.py, full output sim_pacing.txt)

Assumptions: even 60 fps source; refresh 0.05 % off the source clock (phase slides through every 33 s); one-sided gamma jitter, independent per frame,
in-order arrival, no loss; "stalls" row = 2 ms jitter plus a 20-80 ms stall every 2 s on average; GPU decode 2.5 ms on Windows (assumed), 8.4 ms Mac 4K
(measured), 3.8 ms Mac 1440p (scaled by pixels); draw 1 ms; compositor takes what is ready 1 ms before the refresh; 4 seeds x 60 s.
"delay" = capture to compositor, constant network delay left out. "added" = against today. Repeats and skips per second are equal, one number shown.

Windows, 60 Hz
| jitter (sd) | today: repeats/s, delay | framePacing on: repeats/s, added | timestamp buffer, 97th percentile: repeats/s, added | same, 99.5th: repeats/s, added | fixed +1 frame: repeats/s, added |
|---|---|---|---|---|---|
| 1 ms | 1.5, 14 ms | 0.00, +16 | 0.51, +3 | 0.27, +3 | 0.00, +15 |
| 2 ms | 3.2, 15 ms | 0.00, +17 | 0.46, +5 | 0.07, +8 | 0.01, +14 |
| 4 ms | 7.3, 17 ms | 0.03, +22 | 0.81, +9 | 0.21, +14 | 0.26, +13 |
| 8 ms | 14.4, 21 ms | 0.39, +32 | 1.1, +21 | 0.23, +32 | 5.3, +9 |
| 12 ms | 19.4, 27 ms | 0.81, +37 | 3.5, +20 | 0.89, +35 | 13, +5 |
| 16 ms | 23.4, 33 ms | 2.2, +37 | 9.4, +15 (cap 33 ms) | 3.2, +31 (cap 50 ms) | 20, +3 |
| 2 ms + stalls | 3.7, 14 ms | 0.72, +22 | 1.2, +12 | 0.28, +41 | 0.89, +15 |

"trim" variant (stock Pacer, but drop one queued frame when the queue was never empty for 2 s): +5 ms at 1 ms jitter, +10 at 2 ms, +18 at 4 ms with
0.10-0.14 repeats/s; no gain from 8 ms up.

Screen at 120 Hz instead of 60, today's code: extra repeats 0.07 / 1.3 / 6.4 / 15.6 per second at 2 / 4 / 8 / 16 ms, delay 2-4 ms lower. With the stock Pacer
at 120 Hz: 0.00 / 0.09 / 1.4 / 7.1 for +1 to +6 ms, but the 60-in-120 rhythm stays uneven (it takes any frame at any refresh), so it smooths less than at 60 Hz.

Mac M1, 60 Hz
| jitter | stream | today: repeats/s, delay | V-sync on, Vulkan (FIFO): repeats/s, added | V-sync on, Metal renderer: repeats/s, added | timestamp buffer: repeats/s, added |
|---|---|---|---|---|---|
| 2 ms | 4K | 4.0, 21 ms | 0.00, +16 | 0.07, +13 | 0.57, +5 |
| 4 ms | 4K | 7.6, 23 ms | 0.03, +21 | 1.5, +12 | 0.77, +9 |
| 8 ms | 4K | 12.2, 29 ms | 0.36, +29 | 5.7, +13 | 0.92, +19 |
| 2 ms | 2560x1440 | 3.4, 16 ms | 0.00, +16 | 0.07, +14 | 0.54, +5 |
| 4 ms | 2560x1440 | 7.7, 18 ms | 0.03, +21 | 1.3, +13 | 0.78, +10 |
| 8 ms | 2560x1440 | 14.3, 23 ms | 0.39, +30 | 6.6, +13 | 1.05, +20 |

Reading it: the Metal renderer with V-sync is also newest-wins (vt_metal.mm:596-616, 912-937), it only moves the deadline; it is good up to about 2-4 ms jitter.

What it looks like: a repeat+skip pair is one refresh of standing still followed by a double step. At 3-15 per second scrolling, dragging a window and video
look rough although every frame arrived. Typing and a still screen are not affected.

### 2.3 A small adaptive buffer: where it goes

Per frame known today: `du->rtpTimestamp` (90 kHz, capture time on Windows hosts), `du->receiveTimeUs`, `du->enqueueTimeUs`; `frame->pts` already carries the RTP
timestamp to the Pacer (ffmpeg.cpp:2036), `frame->pkt_dts` the decode end (2024).
- `Pacer::submitFrame`: lateness = pkt_dts - pts; keep the minimum and a high percentile of the last 5-10 s.
- `Pacer::handleVsync`: show the newest frame whose pts + minimum + buffer has come, instead of "oldest, one per refresh"; buffer grows at once, shrinks slowly.
- `DxVsyncSource`: hand over the time of the refresh; today only `1000 / fps` is passed.
- macOS: new source next to dxvsyncsource.cpp and one more case in the switch at pacer.cpp:282-299; the presentation must then use FIFO or the display link.
Limits: timestamps wrap after 13.3 h (32 bit at 90 kHz); repeated frames and all frames from Mac hosts carry no capture time (section 7).

## 3. Why the Mac uses Vulkan (libplacebo)

ffmpeg.cpp:1008-1023
```cpp
case AV_HWDEVICE_TYPE_VIDEOTOOLBOX:
    // Prefer the libplacebo (on MoltenVK) renderer unless explicitly opted out
    if (params->renderer == RS_AUTO || params->renderer == RS_VULKAN) return new PlVkRenderer(...);
    if (params->renderer == RS_AVSBDL) return VTRendererFactory::createRenderer();
    else return VTMetalRendererFactory::createRenderer(true);
```
Upstream's choice: commit ca7d61f5 (2026-06-14) "Prefer libplacebo on macOS when available", part of v6.2.0. `git diff v6.2.0..HEAD` of our fork has no file under
app/streaming/video. Our only video setting on the Mac is `enableVsync=false` (sessionmodel.cpp:398-404, since 0.1.24), made because the pointer was
part of the picture. Since 0.1.41 the pointer is drawn by the client for Mac hosts and Windows hosts from 0.1.41 (sessionmodel.cpp:225, 381), so that reason is left only for older
Windows hosts [I].

Values: `RS_AUTO, RS_VULKAN, RS_METAL, RS_AVSBDL` (streamingpreferences.h:48-55).

| option | what changes | cost |
|---|---|---|
| Vulkan, V-sync on | FIFO; wait happens in `waitToRender`, before the frame is picked (6e231778) | +16-21 ms at 2-4 ms jitter, almost no repeats |
| Metal, V-sync on | CAMetalDisplayLink, latency 1 (macOS 14+, Apple silicon, vt_metal.mm:810-823) | +12-13 ms, repeats return above 4 ms jitter; Rec 601 instead of 709 |
| AVSampleBuffer | oldest path, only one where framePacing does something on the Mac | 1 V-sync wait; upstream keeps it as the fallback |
| stay, but smaller stream | decode, wire time, drawing all go down | none on this screen, see section 6 |

Copies: none in the picture path. VideoToolbox surface -> Metal texture -> Vulkan image (plvk_objc.mm:61-150) [V].
Decode at other sizes: only 4K was ever measured. Scaled by pixel count [I]: 2560x1440 = 3.7-4.6 ms, 2560x1600 = 4.2-5.2 ms (4K: 8.4-10.4). At 8.4 ms the M1 can do at most
about 119 frames per second at 4K, so 4K120 does not fit, and a backlog after a stall drains at only twice real time; the log has one "Video decode unit queue overflow" (00:10:08),
which costs a key frame.

Probe: MacBook Pro 13 (M1), macOS 27.2.1, panel 2560x1600, mode 1440x900 points @2x = 2880x1800 backing pixels, 60 Hz.

## 4. Statistics and hooks

- Toggle: input/keyboard.cpp:64. Text and numbers: ffmpeg.cpp `stringifyVideoStats` 805-977, `addVideoStats` 757-803; struct decoder.h:11-34.
- One-second window closes in `FFmpegVideoDecoder::submitDecodeUnit` 2121-2142 (decoder thread, only when a frame arrives: no frame, no report).
- End of session: `reset()` 304-306 -> `logVideoStats` 979-989.
- `totalReassemblyTimeUs` (2184, first packet to complete frame) is summed but never printed. Bitrate lines are compiled out (`DISPLAY_BITRATE` is not defined).

(a) One line every 10 s, about 15 lines of code: a second `VIDEO_STATS m_TenSecondStats`, fed at 2136 with `addVideoStats(m_ActiveWndVideoStats, m_TenSecondStats)`; every tenth
time one `SDL_LogInfo` and `SDL_zero`. 192 minutes = 1152 lines, about 200 kB. Print: received fps, new frames (`framesWithHostProcessingLatency`), lost, pacer dropped, RTT, assembly,
decode, queue, render, Mbps (`m_BwTracker`), lateness p50/p95/max.

(b) To SessionModel: new signal on `Session` (session.h:137-153) with a small struct, emitted at 2136 through `Session::get()` (session.h:114). The decoder thread is not the thread of
SessionModel, so Qt queues it; connect next to `connectionStarted` in `SessionModel::startSession` (sessionmodel.cpp:407). SessionModel already works during a stream (the toolbar calls
`changeQuality`). SessionModel needs its own 2 s timer for "no report = link dead".

| number | source today | missing |
|---|---|---|
| lost frames | networkDroppedFrames / totalFrames | nothing |
| lost packets | `reportFinalFrameFecStatus` (RtpVideoQueue.c:93-109) knows them, only for frames that failed | `LiGetRTPVideoStats` (VideoStream.c:417): packetCountVideo/Fec count *expected* packets (717-718); recovered, failed, out-of-order are never filled for video. Fill them in RtpvAddPacket / reconstructFrame |
| RTT | `LiGetEstimatedRttInfo` | ENet smoothing 1/8, 1/4 |
| frame assembly | totalReassemblyTimeUs / receivedFrames | print it |
| queueing on the way | enqueueTimeUs - rtpTimestamp, minus its minimum | new, 10 lines; this is the early sign of a full link, before loss |
| decode | totalDecodeTimeUs / decodedFrames | Windows shows CPU time only |
| shown frames | none | Windows: `IDXGISwapChain::GetFrameStatistics` after d3d11va.cpp:827 (documented for the flip model; not reliable with several monitors). Mac: `addPresentedHandler` in the Metal renderer; not reachable through libplacebo |

What a client can do with it today: only restart the stream. `SessionModel::changeQuality` (604-616) interrupts and relaunches; from the logs the start of a stream takes 1-7 s
("Video bitrate" line to "Video stream is" line, 9 starts). An adaptive bitrate therefore needs a live change on the host.
The library already reports loss to the host every 100 ms (0x5502, ControlStream.c:1398-1443) and the host ignores it (SUN/src/stream.cpp:1169-1242 has no handler).

## 5. After a frame that cannot be repaired

Picture: freezes on the last good frame. Never partial: a frame reaches the decoder only when complete, and complete P frames that follow a loss are thrown away
until recovery (VideoDepacketizer.c:1079-1101).

- With RFI (HEVC/AV1, NVIDIA hosts; both renderers announce it: d3d11va.cpp:1499-1503, plvk.cpp:1299-1303): request goes out when the loss is noticed, and again, with a growing range, for every
  complete frame thrown away (1091-1096). Requests that pile up are merged into one (ControlStream.c:1597-1620). The host treats a range it already handled as done
  (SUN/src/nvenc/nvenc_base.cpp:806-809), so repeats are harmless.
- The host widens the range to the last encoded frame; from 5 frames on (HEVC keeps 5 references, nvenc_base.cpp:412, 823-826) it sends a key frame. The logs agree: after 1-3 lost
  frames a P frame came, after 5 and more a key frame.
- Without RFI (Mac hosts): key frame only, and the request waits for the first complete frame after the loss (1084-1089, on purpose, to not add load to a broken link).
- 120 thrown-away frames in a row = one more key frame request (99-132).
- Early notice ("speculative"): as soon as more packets are missing than parity can replace, but switched off for 5 minutes after any packet arrives out of order (RtpVideoQueue.c:161-178, 211-226).
- A key frame is not a bandwidth spike: the encoder buffer is one frame (nvenc_base.cpp:281), the first pictures are just softer [I].
- The host reads requests at the top of its encode loop and then waits for a new picture, up to 33 ms on a still screen (SUN/src/video.cpp:2461-2512).

One lost frame, RTT 14 ms, 60 fps [C]: noticed 0-17 ms + request 7 + next capture 0-17 + encode 3-8 + way back 7 + assembly and decode 3-15 = 20-70 ms, that is 2-4 frames.

Freezes found in the logs (the reported "3 to 14 frames, up to 230 ms" is too low, because whole-frame blackouts leave no "Unrecoverable" line):
| session | frames missing | length |
|---|---|---|
| Windows client, 2868x1320, 100 min | 18, 30, 14, 105 | 0.30, 0.50, 0.23, 1.75 s |
| Windows client, 4K, 192 min | 2 | false alarm of the early notice after reordering |
| Mac client, 4K, 13 min | 67 frames with 3 good ones between | 1.1 s |

The four Windows freezes sit close together (minute 15:21, 15:23, 15:35, 18:54 of a 100-minute session): a few bad minutes, then nothing. On the third one a single frame was damaged
(17 of 22 packets), 13 complete frames followed and were all thrown away, 14 requests went out, and the answer was a key frame at 54303. So the first request reached the host only after it had encoded
54302, about 220 ms later: the link stood still in both directions and then delivered everything at once [I]. That is a delay stall, not loss.
Freezes are rare (4 in 100 minutes, 2 in 13), uneven display is constant. For "still stutters noticeably" the missing pacing is the more likely cause on the client side [I].

Can it be shortened? Blackouts: no. Tail: a) request the key frame at once for hosts without RFI (saves 1 frame), b) 5-minute pause of the early notice to some seconds (up to 1 frame), c) resend of
missing packets: with RTT 14 ms a resend beats a new reference frame and later frames stay usable; needs both ends (new control message, short packet history on the host). d) decoding on
without the lost reference: broken picture until the next key frame, not advisable for text.

## 6. Stream size, window size, screen

Now: `applyNativeQuality()` (sessionmodel.cpp:180-194) takes the host screen and `getDefaultBitrate(w,h,fps)`; client screen and link are not looked at.
Window: `getWindowDimensions` (session.cpp:1326-1407): fits = 1:1, otherwise 80 % of the usable area. So a 4K stream on a 4K Windows screen starts at about 80 % and is never 1:1 until full screen.

Mac, 4K stream: window 1152x648 points = 2304x1296 backing pixels, which the display maps to 2048x1152 real pixels. Full screen 2880x1620 backing = 2560x1440 real pixels.
Scaling happens twice: libplacebo fast/bilinear 3840 -> 2304 or 2880, then the system 2880 -> 2560 [V sizes, I the display step]. Windows: one bilinear sample, no mipmaps (d3d11va.cpp:1612-1636, 1842), aspect kept (888-942).

A smaller request does not change the host's resolution: the picture is scaled on the host GPU, aspect kept, one bilinear sample for luma (SUN/src/platform/windows/display_vram.cpp:692-720, 918).
A Mac host captures at the requested size directly (display.mm:209-210).

Rule:
```
panel = physical pixels of the client screen the window opens on
        Windows: QScreen size x devicePixelRatio;  macOS: native panel mode, StreamUtils::getNativeDesktopMode (streamutils.cpp:259+),
        NOT points x scale (that gives 2880x1800 on a 2560x1600 panel)
k     = min(1, panel.w / host.w, panel.h / host.h)
k > 0.9 -> host size unchanged (a small non-integer shrink blurs text and saves little)
else    -> even(host.w x k) x even(host.h x k)
bitrate = min(getDefaultBitrate(size), what the link carries)
```
Use the full screen size, not the current window: a size change restarts the stream (1-7 s).
| case | today | rule |
|---|---|---|
| 4K host, M1 Mac | 3840x2160, 80 Mbps, decode 8.4-10.4 ms | 2560x1440, 40 Mbps, decode about 4 ms [I], 44 % of the pixels, no lost luma detail on this panel |
| 4K host, 4K Windows screen | 3840x2160, 80 Mbps | the same; only bitrate should follow the link |
| 2868x1320 host, 4K screen | 2868x1320, 41 Mbps | the same |
Price on the Mac: colour is sent at half resolution (4:2:0), so coloured small text gets softer (1280x720 instead of 1920x1080 colour samples).

## 7. Corrections to the evidence we started from

1. "RTT 29 ms variance 23" is ENet's smoothed value at the last one-second report (`addVideoStats`, 780), not the session average. The 13-minute Mac stream ended with a dead link, so it shows the end. The
   100-minute Windows session with four long freezes ended with RTT 1 ms, variance 3: that looks like a local link, not the internet [I].
2. 38-40 fps on the Mac is not lost frames (loss 0.34 % and 0.00 %). A still screen is sent at 30 fps only: `config.framerate / 2` (SUN/src/video.cpp:2461), host log "Minimum FPS target set to ~30fps" 23 times. 40 fps = about one third
   of the time moving at 60 and two thirds still at 30 [I]. `framesWithHostProcessingLatency` counts only new pictures and would settle it; it is never printed.
3. "Frames dropped due to network jitter" counts frames dropped from the Pacer / render queue. Frames replaced by the compositor and frames thrown out by `dropFrameForEnqueue` (pacer.cpp:394-401) are not in it.
4. Windows decode and render times are CPU time.
5. RTP timestamp = capture time on Windows hosts (SUN/src/stream.cpp:1726-1734, display_vram.cpp:1372-1375). Repeated frames and every frame of a Mac host (no file in src/platform/macos sets a time) get the end of
   the previous frame's send slot instead: too old by one frame interval. Host latency is then 0 / not shown, which is how to recognise them.
6. Another Windows client ran "Vulkan (libplacebo)" because "SDL_DXGIGetOutputInfo() failed: Couldn't find matching adapter" (specs/001 evidence, local-cursor-0.1.41.txt; PROJECT_SNAPSHOT.md:113): not every Windows client is on D3D11.

## 8. Not known

- The real distribution of arrival delay. No log has it; all repeats/s above are simulated.
- Whether DWM / WindowServer show the window directly (one refresh less) or composed.
- M1 decode time below 4K; GPU decode time on Windows.
- How host-side bilinear shrinking 3840 -> 2560 looks on small text, compared with today's two steps.
- How many of the 40 fps were new pictures.
- Whether the early notice being off for 5 minutes matters: how often packets arrive out of order on the user's links (8 times in 192 minutes in one session).
