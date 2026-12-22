# Windows host path: capture -> encode -> send (read-only research notes)

Paths: `SUN/` = `F:/01_Project/Pr_RemoteControl/upstream/sunshine/`, `MCC/` = `F:/01_Project/Pr_RemoteControl/upstream/moonlight-qt/moonlight-common-c/moonlight-common-c/src/`,
`ENET/` = `SUN/third-party/moonlight-common-c/enet/`, `WG/` = `<GOPATH>/pkg/mod/github.com/tailscale/wireguard-go@...5d2f71d36889/`.
Marks: **[V]** = read in code / measured in a log or probe. **[I]** = inference. Nothing was built, started or changed. No capture or NVENC probe was run (a live session was on).

---------------------------------------------------------------------------------------------------
## 0. What matters most (short)

1. Nothing in the host reacts to a slow path. It keeps sending ~86 Mbps on the wire until the session ends. The client already reports every damaged frame (0x5502) and the host throws the report away.
2. The bitrate can be changed in the running NVENC encoder from the encode loop. No code for it exists yet; `create_encoder` does not keep its parameters. A public Sunshine fork does exactly this in the same class.
3. The pacer sends at ~800 Mbps whatever the stream bitrate is: a full 4K60 frame leaves in 1.3-1.6 ms as 63+63+32 packets. The FEC packets are the last ones out.
4. The bad stretch in the Mac log shows both patterns: first ~20 % of everything arrives (path collapsed), later the tail of the burst is cut (parity 15 % vs data 49 % received).
5. 236 ms host latency: cannot be located (other PC, its log is missing). The best code-based fit is the FIRST frame of a session on a still screen: 16.7 + 200 ms (lock held by AcquireNextFrame) + convert/encode. Not a mid-stream stall.
6. The 5-second capture loss costs no encoded frame after patch 0009. The visible freeze that remains is another one: 4 of 16 sessions rebuilt capture 2.3-4.8 s after connecting, 0.34-1.3 s each time.
7. The 36,339 log lines come from TWO loops: our 10 s poll (~15.2 k) and Sunshine's own 5 s "revert display config" retry (~21.1 k) that never ends while no monitor is available.

---------------------------------------------------------------------------------------------------
## 1. One frame, AcquireNextFrame -> last UDP send

### Threads
| Thread | Code | Priority (process is HIGH_PRIORITY_CLASS while streaming, misc.cpp:1192) |
|---|---|---|
| `video::capture` | `captureThread` SUN/src/video.cpp:1571, `display_base_t::capture` SUN/src/platform/windows/display_base.cpp:285-429 | critical = THREAD_PRIORITY_HIGHEST |
| `session::video` | `videoThread` SUN/src/stream.cpp:2135 -> `capture_async` video.cpp:2902 -> `encode_run` video.cpp:2427-2539 | high = ABOVE_NORMAL (2932) |
| `stream::videoBroadcast` (one for all sessions) | `videoBroadcastThread` stream.cpp:1527-1847 | high (1534) |
| control | `controlBroadcastThread` stream.cpp:1168-1420 | critical (1310) |
| tunnel | `meridiandesk-svc.exe` (WireGuard in user space) | **NORMAL, base 8** (probe) |

Thread priority map: misc.cpp:1114-1139.

### Stages, waits, queues [V unless marked]
| # | Stage | Wait | Can it hold / drop a frame |
|---|---|---|---|
| 1 | pacing sleep display_base.cpp:338-355 | until group_start + n x 16.67 ms, then `snapshot(0ms)` (356) | DWM merges newer updates into one frame |
| 2 | no group: `snapshot(200ms)` (369); on timeout `sleep_for(10ms)` (398) | up to 200 ms on a still screen | after >=200 ms of stillness an update can wait up to 10 ms more |
| 3 | `duplication_t::next_frame` 146-188, `display_ddup_vram_t::snapshot` display_vram.cpp:1352-1758: CopyResource into a pooled shared texture | keyed mutex `AcquireSync(0, INFINITE)` 244-255; pool of 12 images, 1 ms retry when all are in use (video.cpp:1617-1712) | holds, no drop |
| 4 | hand-over `images->raise(img)` video.cpp:1730 | **single slot event** (thread_safe.h:24-210) | **a slower encoder silently loses the older frame** (latest wins) |
| 5 | `encode_run` loop 2481-2538: RFI events 2484, IDR event 2490, `images->pop(max_frametime)` 2503 | up to 33.3 ms (min fps = framerate/2, 2461) then re-encodes the old picture | a still screen is sent at 30 fps, so "incoming 40/38 fps" averages can simply be a partly still desktop [I] |
| 6 | `convert` display_vram.cpp:478-548 | keyed mutex INFINITE (499) | holds |
| 7 | `nvenc_base::encode_frame` nvenc_base.cpp:717-799, strictly one in / one out | `wait_for_async_event(100)` (763) | >100 ms = error line, empty packet, encoder rebuilt (0 such lines in all 6 host logs) |
| 8 | `packets->raise` video.cpp:1952 -> mail queue | **32 elements; when full the WHOLE queue is cleared** (thread_safe.h:432-437, size 851) | drops up to 32 frames at once if the send thread falls >0.5 s behind |
| 9 | FEC + pacing + `platf::send_batch` stream.cpp:1602-1837 | sleeps only between groups, see section 3 | <=1.65 ms per full 4K frame |
| 10 | SO_SNDBUF 1 MB (1983-1988) -> wintun ring **8 MiB** (WG/tun/tun_windows.go:87) | ring = ~0.8 s of stream at 80 Mbps (computed) | a stalled service means delay, not loss, up to 0.8 s |
| 11 | WireGuard queues 128 staged / 1024 outbound (WG/device/queueconstants_windows.go:9-13), one UDP write per packet on Windows, 7 MiB socket buffer (upstream/tailscale/wgengine/magicsock/magicsock.go:90) | runs at normal priority | jitter when the CPU is busy [I] |

Host processing latency (what the client shows) = `now - frame_timestamp` when the send thread pops the packet (stream.cpp:1589-1600). It covers 3-8, not FEC, pacing or sending.

### Clock bug found on the way [V]
`qpc_time_difference` SUN/src/platform/windows/misc.cpp:1781-1793
```cpp
return std::chrono::nanoseconds((int64_t) ((pc1 - pc2) * frequency / std::nano::den));   // should be * 1e9 / frequency
```
QPC is 10,000,000 Hz here (probe `[Stopwatch]::Frequency`), so the result is 10,000 x too small: `frame_timestamp` (display_vram.cpp:1375) is the time AcquireNextFrame returned, not the present time. The host latency figure hides the wait between present and acquire (0-16.7 ms at 60 Hz). An old LastPresentTime can therefore not inflate the figure.

### Numbers, 4K60 "80 Mbps" [V, sizes confirmed by the client log: "needed" peaks at 129-134]
- rtsp.cpp:1259-1279: 80000 x 0.8 (FEC share) - 512 (audio) - 500 = **62,988 kbps** for the encoder -> VBV = one frame = **131 KB max per frame**.
- packetSize 1024 (client treats MTU < 1500 as VPN), blocksize 1040, payload 1008 -> **131 data + 27 parity = 158 packets**, 164 KB of UDP payload.
- on the wire with WireGuard ~1132 B per packet -> **179 KB per frame, ~86 Mbps** (computed; ~20 B more per packet over IPv6).
- The tailnet range counts as LAN (network.cpp:33 and fc00::/7 at 46-49) -> `lan_encryption_mode` NEVER -> no AES on video (rtsp.cpp:933-945).

---------------------------------------------------------------------------------------------------
## 2. Changing the bitrate in a running session

### NVENC: yes, one call, no new encoder
Header `build/sunshine/_deps/nv_codec_headers_13_1-src/include/ffnvcodec/nvEncodeAPI.h:2319-2348`:
`NV_ENC_RECONFIGURE_PARAMS {version, reserved, reInitEncodeParams, resetEncoder:1, forceIDR:1, ...}`, VER = STRUCT_VERSION(2)|1<<31 (13.x), STRUCT_VERSION(1)|1<<31 (11, 12). `resetEncoder` with enablePTD=1 forces an IDR. Capability: `NV_ENC_CAPS_SUPPORT_DYN_BITRATE_CHANGE` (13_1:984).
NVIDIA guide 13.0 section 8.4: bitrate, frame rate, resolution may change; not GOP, sync/async, max size, PTD, bit depth, chroma. Split-frame mode is not mentioned. https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html

What our `nvenc_base` lacks [V]:
- `create_encoder` (nvenc_base.cpp:568-681): `init_params` (615) and `enc_config` (664) are **locals**, `init_params.encodeConfig = &enc_config` (668) points at the stack. Nothing is kept.
- no use of `nvEncReconfigureEncoder` anywhere in SUN/src or in our patches.
- values that must follow the bitrate: `averageBitRate` (279) and `vbvBufferSize = bitrate*1000/framerate` (281-284, only when the custom-VBV capability is there). Two-pass (269-276) and split-frame (231-254) stay as they are because the saved structs are passed back unchanged.

Sketch (files: src/nvenc/nvenc_encoder.h:28-72, nvenc_base.h, nvenc_base.cpp):
```cpp
// nvenc_base.h, private: saved_init, saved_config, saved_fps, saved_vbv_pct, can_change_bitrate
bool nvenc_base::set_bitrate(int kbps) {
  if (!encoder || !can_change_bitrate) return false;
  NV_ENC_CONFIG cfg = saved_config;
  cfg.rcParams.averageBitRate = kbps * 1000;
  if (cfg.rcParams.vbvBufferSize) cfg.rcParams.vbvBufferSize = kbps * 1000 / saved_fps * (100 + saved_vbv_pct) / 100;
  NV_ENC_RECONFIGURE_PARAMS p = {.version = NV_ENC_RECONFIGURE_PARAMS_VER};
  p.reInitEncodeParams = saved_init;  p.reInitEncodeParams.encodeConfig = &cfg;   // resetEncoder = forceIDR = 0
  if (nvenc_failed(nvenc->nvEncReconfigureEncoder(encoder, &p))) return false;
  saved_config = cfg;  return true;
}
```
Evidence that this works without an IDR:
- GStreamer changes averageBitRate, maxBitRate and vbvBufferSize together as a "soft" reconfigure, both flags 0, guarded by the same capability. https://raw.githubusercontent.com/GStreamer/gstreamer/main/subprojects/gst-plugins-bad/sys/nvcodec/gstnvh265encoder.cpp and gstnvencoder.cpp
- A public Sunshine fork has `nvenc_base::set_bitrate` in the same class: saves init params + config as members, points `encodeConfig` at the saved config, copies it for each call. **But for HEVC it sets resetEncoder = forceIDR = 1 when the bitrate goes UP**; downward changes go without. The comment only says "reset encoder state when HEVC bitrate rises", no reason. https://raw.githubusercontent.com/qiin2333/foundation-sunshine/master/src/nvenc/common_impl/nvenc_base.cpp
- FFmpeg's own nvenc wrapper always sets both flags (IDR on each change); that is a choice of FFmpeg, not a limit of the API.
Warnings:
- never touch frameRateNum: a frame-rate change does force an IDR (https://forums.developer.nvidia.com/t/125469).
- a forum report of NV_ENC_ERR_INVALID_VERSION from code based on Sunshine's nvenc_base (https://forums.developer.nvidia.com/t/296299) is unresolved. Saving only `init_params` leaves `encodeConfig` pointing at a dead stack variable, whose `version` is garbage; that would give this error [I].
- not tried on the RTX 5080 (2 encoders, log says `sfe-auto`): split-frame + reconfigure needs a prototype.

### Who may call it, how to hand the value over
All NVENC calls run on `session::video`. `encode_frame` is synchronous, so between two loop turns no frame is in flight. Read the new value in `encode_run` right after the IDR block (video.cpp:2490-2497), before `images->pop`. Hand-over like the IDR event: `MAIL(bitrate)` in globals.h:50-61, `event_t<int>` in `session_t::video` (stream.cpp:518-519, created at 2339-2340), raised from the control thread. A one-slot event keeps only the newest value, which is what we want.
`encode_session_t` (video.h:424-452) gets `virtual bool set_bitrate(int) { return false; }`, overridden in `nvenc_encode_session_t` (video.cpp:557-630) and `avcodec_encode_session_t` (431-552).
Fallback when it returns false: put the new value into `config` and leave `encode_run`; the `while` in `capture_async` (2934-2983) builds a new encoder. `encode_run` takes `config_t` **by value** (2431), `capture_async` has a reference, so the write must happen there. Cost: **46-82 ms** (22 real session starts on this PC, median 54; probe runs up to 240 ms) plus one IDR, roughly 3-6 frames.
An IDR costs no extra bandwidth here: VBV is one frame and lowDelayKeyFrameScale is 1 (267); I-frames in the client log needed <=134 packets like the others. The price is a softer picture for a moment.

### avcodec path (bundled FFmpeg libavcodec 63.1.101, commit bf1b838; source read, symbols checked with nm)
| Encoder | Runtime change | Result |
|---|---|---|
| hevc/h264_qsv | yes: per frame `update_bitrate` -> drain -> `MFXVideoENCODE_Reset` | whether an IDR results: not confirmed |
| libx264 | yes: `reconfig_encoder` -> `x264_encoder_reconfig` | no key frame forced |
| *_nvenc through FFmpeg | yes, but resetEncoder=1 + forceIDR=1 | IDR each time; not our path |
| *_amf | no code for it | rebuild |
| libx265, *_mf, libsvtav1 | no code for it | rebuild |
The fork above draws the same line (`supports_bitrate_update()`: libx264, *_qsv, *_nvenc) and rebuilds the others. For qsv/x264 set `bit_rate`, `rc_max_rate`, `rc_min_rate`, `rc_buffer_size` as in video.cpp:2241-2273 (qsv has CBR_WITH_VBR and NO_RC_BUF_LIMIT, 982: bit_rate one below max, no buffer size).
All Windows encoders have PARALLEL_ENCODING (video.cpp:766, 982, 1097, 1160, 1237), so `encode_run_sync` needs no change on Windows.

---------------------------------------------------------------------------------------------------
## 3. Packet pacing (stream.cpp:1662-1825)

```cpp
size_t ratecontrol_packets_in_1ms = std::giga::num * 80 / 100 / 1000 / blocksize / 8;   // 1664 -> 96 at blocksize 1040
size_t send_batch_size = 64 * 1024 / blocksize;  /* 1670 */  min(64, ...)               // 1674 -> 63
auto ratecontrol_frame_start = std::max(ratecontrol_next_frame_start, now());           // 1677
// before each batch:
if (group_sent >= packets_in_1ms || frame_sent == 0) {                                  // 1777
  due = frame_start + 1ms * frame_sent / packets_in_1ms;  if (now < due) sleep(due - now);  group_sent = 0; }
// 1823: next_frame_start = frame_start + 1ms * frame_sent / packets_in_1ms
```
- The pace is fixed at 80 % of 1 Gbps of UDP payload. It does not know the stream bitrate or the path.
- 158 packets: 63 + 63 back to back at t=0 (131 KB), last 32 at **1.31 ms**. A 170 KB encoded frame (169+34 = 203 packets): 63/63/63/14, also out by ~1.31 ms (plus ~0.7 ms at 1 Gbps line rate).
- Shards go out in index order, so all parity packets sit in the last batch.
- Batches are one `WSASendMsg` with UDP_SEND_MSG_SIZE (misc.cpp:1447-1548). Timer = high-resolution waitable timer (misc.cpp:1807-1852).

### Model against one FIFO bottleneck (own calculation, 158 packets x 1132 B, 60 fps)
| Path | peak queue today | last packet out | pace 1.5 x stream (129 Mbps) | pace 2 x (172 Mbps) |
|---|---|---|---|---|
| 50 Mbps | 169 KB | 28.6 ms | 112 KB / 28.6 ms | 131 KB / 28.6 ms |
| 80 Mbps | 163 KB | 17.9 ms | 75 KB / 17.9 ms | 102 KB / 17.9 ms |
| 100 Mbps | 159 KB | 14.3 ms | 50 KB / 14.3 ms | 82 KB / 14.3 ms |
| 150 Mbps | 149 KB | 9.5 ms | 14 KB / 11.1 ms | 36 KB / 9.5 ms |
| 300 Mbps | 119 KB | 4.8 ms | 11 KB / 11.0 ms | 15 KB / 8.0 ms |
| 1 Gbps | 2 KB | 1.6 ms | 1 KB / 10.9 ms | 1 KB / 7.7 ms |
Below ~86 Mbps the queue grows with every frame whatever the pace; only a lower bitrate helps:
| Path | growth per frame | 256 KB buffer full | 1 MB full | then lost | encoder bitrate that fits (90 % of path) |
|---|---|---|---|---|---|
| 30 Mbps | +116 KB | 37 ms | 143 ms | 65 % | 20 Mbps |
| 40 | +96 | 45 ms | 174 ms | 53 % | 26 |
| 50 | +75 | 57 ms | 223 ms | 42 % | 33 |
| 60 | +54 | 79 ms | 309 ms | 30 % | 40 |
| 80 | +12 | 350 ms | 1.4 s | 7 % | 53 |

### What the bad stretch in the Mac session says (Moonlight-1797847003.log, frames 1513-1576, 54 of 64 lost) [V numbers, I reading]
- all bad frames: ~39 % of the packets sent arrived; about 26 Mbps delivered while ~65 Mbps were sent (assuming 60 fps).
- frames 1513-1535 (22 bad): data 35 %, parity 23 %; in 15 of the 22 only 12-30 % of the data arrived with about the same share of parity, even for small frames (17, 24, 30 packets needed). Not a burst effect: the path itself collapsed. The very first bad frames were small, so a lower bitrate would not have prevented the start.
- frames 1536-1576 (32 bad): data 49 %, parity 15 %; in 20 of 32 the head arrived and the tail (parity) was cut, e.g. 1540: 63/69 + 0/14, 1571: 87/90 + 0/18, 1576: 106/126 + 0/26. That is a queue overflowing inside one burst. Pacing and a lower bitrate both address this part.
- other sessions: 192 min at 4K60 80 Mbps with 0.00 % loss and the same bursts, so bursts are harmless on a good path.

### Where a tied pace goes
1664 (rate), 1670-1674 (batch = ~1 ms worth, e.g. 19 packets), 1777-1787 (use ns per packet; whole packets per ms are too coarse at low rates), 1823 (carry-over).
Reference: the same fork (src/streaming/video_pacing.h) raises the rate until the frame fits **50 % of the frame interval**, does not pace a frame while another one waits in the queue, only paces frames above a size threshold, and caps the next start at one frame interval. For our full frame that is 8.3 ms = 172 Mbps, the "2 x" column.
Cost: up to ~6 ms more latency for a full-size frame on a fast path; keep today's pace when the control-channel RTT is LAN-like (the address cannot tell: tailnet counts as LAN). The one send thread serves all sessions, so its sleep must stay well under a frame interval.

---------------------------------------------------------------------------------------------------
## 4. Control messages from the client

| Type | Host does | Congestion signal? |
|---|---|---|
| 0x5502 `SS_FRAME_FEC_STATUS` (MCC/Video.h:57-70) | **no handler**: hex dump at debug level (stream.cpp:742-748). In the host table 0x5502 is only the outgoing "Set RGB LED" (76) | **best one**: per damaged frame total/received data and parity counts. Sent for recovered and lost frames (MCC/RtpVideoQueue.c:93-109, calls 346/598/644) |
| 0x0301 invalidate reference frames | 1203-1214 -> event -> `nvenc_base::invalidate_ref_frames` | yes, fastest (sent at once), but no amount |
| 0x0302 IDR | 1197-1201 -> event | yes, coarse |
| 0x0200 ping, every 100 ms, reliable | verbose log only (1169) | shows the client is alive |
| 0x0201 loss stats | 1181-1195 parses count/ms/last good frame, verbose log only | never sent to Sunshine hosts by this client |
| 0x0206 input, 0x0305/0x0307 start | input / log | no |
Reports 0x5502 leave with the 100 ms ping loop (MCC/ControlStream.c:1398-1443, unsequenced), so they arrive in batches up to ~100 ms late. Frames that arrive whole are not reported; the host knows the total from `session->video.lowseq`.
The stock Moonlight clients send it too when the host says it is Sunshine (`IS_SUNSHINE()`, ControlStream.c:455-460), so a host-side controller also covers the iPhone client without a protocol change.

**Round-trip time is available on the host** (corrects my first assumption): `peer->lastReceiveTime` is set only when an ACK arrives (ENET/protocol.c:913), so the host pings by itself 500 ms after the last ACK (protocol.c:1645-1654, enet.h:232) and refreshes `roundTripTime`/`roundTripTimeVariance` (874-889, gain 1/8). At 2 samples/s that is slow (~4 s time constant); `enet_peer_ping_interval(peer, 100)` on connect (stream.cpp:779-781) would make it ~0.8 s. Read it only on the control thread. The session loop there runs at least every 150 ms (1317-1387): a natural place for a controller.

Host reaction to loss today: `invalidate_ref_frames` (nvenc_base.cpp:801-836) widens the range to the last encoded frame; range >= DPB (5) -> IDR. During the burst the client sent one request per lost frame, all starting at 1513, so about every third frame became an IDR (every third frame in the log is smaller, 66-76 packets needed) [I]. Rate stayed the same.

Reference thresholds from the fork's fallback controller (src/streaming/abr.cpp): loss > 5 % -> x0.7 at once; 2-5 % -> x0.9, at most every 3 s; < 0.5 % for 5 reports -> x1.05. It ignores RTT.

---------------------------------------------------------------------------------------------------
## 5. What can push host latency to 236 ms

The session (13 min, Mac client) has no counterpart in this PC's host logs: it was another Windows PC. The client keeps only min/max/avg, so the moment is unknown.
Max per session elsewhere: 18-61 ms; average 3.3-9.9 ms.

Candidates, best fit first:
1. **First frame on a still screen** [I, code path V]. `encode_run` makes a dummy image on the CAPTURE device (video.cpp:2475-2476 -> display_vram.cpp:2007 -> CreateTexture2D 1965). The capture thread holds that device's lock for the whole AcquireNextFrame call; upstream's own comment says so (display_base.cpp:381-398). Still screen: first image at t0, `snapshot(0)` at t0+16.7, then the lock is held up to 200 ms, then dummy + convert + encode: 16.7 + 200 + ~20 = ~236 ms. The log line "Minimum FPS target" is printed BEFORE that step (2463), so the log cannot show it. This session also had the longest wait for the first video packet (500 ms, others 300-400; 100 ms steps, weak hint).
   One frame at connect time, not a stutter.
2. Encoder rebuild in mid-session: images wait 31-58 ms for the new encoder on this PC (19 starts), probe creations up to 240 ms.
3. GPU: NVENC wait may reach 100 ms without a log line; keyed-mutex waits are INFINITE. The process asks for REALTIME GPU priority with HAGS on (display_base.cpp:750-770; upstream warns there of freezes on NVIDIA with HAGS, DX12 games or full VRAM; switch `nvenc_realtime_hags`).
4. CPU while compiling: host threads run at 14-15, above normal compile jobs, so plain CPU load should not stop them [I]. Memory pressure, driver DPCs and disk paging still can. The part that does compete is the **service**: base priority 8, 55 threads, and it encrypts every packet. That shows up as network jitter, not in this figure.
Ruled out: `enable_mouse_keys()` per frame (video.cpp:2537) only does work when no mouse is present; 0 such lines. Frame > 100 ms in NVENC: 0 error lines.
How to pin it down without code: run a host with `min_log_level = debug`; stream.cpp:1536 then prints min/max/avg "Frame processing latency" periodically.

---------------------------------------------------------------------------------------------------
## 6. Capture lost every 5.00 s (sunshine.log.3)

- 129 losses in the file, 127 of them in one session: 12-18 18:26:38, 10.5 min, period 5.0003 s. It is the only one of 16 sessions on a different screen (3840x2160 at 144 Hz). Recovery times: 0 ms x73, 1 x16, 2 x27, 3 x5, 4 x8.
- Code: `next_frame` -> `reduplicate_in_place` (display_base.cpp:232-279) makes a new duplication on the same device and returns `timeout`. No IDR, no encoder rebuild, image pool, shared textures and cursor textures stay; every later frame is a full CopyResource anyway, so there is no forced full copy to pay for. Three losses within 1 s -> full rebuild.
- Lost during the paced `snapshot(0)`: `snapshot(200)` follows at once, no sleep. Lost during the 200 ms wait: one `sleep_for(10ms)` (398).
- For the viewer: no encoded frame is lost; one frame comes later by the recovery time + the wait for the next screen update (<=6.9 ms at 144 Hz), + at most 10 ms, and the pacing group restarts. Practically invisible [I]; before patch 0009 it was a 0.3-0.4 s freeze. No client log covers that session.
- After DuplicateOutput the first AcquireNextFrame may come with LastPresentTime = 0 and would then be treated as "no update" (display_vram.cpp:1364-1370); harmless, the old picture is re-encoded. Not probed.
- Trigger not proven (snapshot file suspects another resident remote-control program with a virtual display).

### The freeze that is still there: 2-5 s after connecting [V timings, I cause]
| Session | lost at | rebuilt until | picture frozen |
|---|---|---|---|
| 12-20 10:29:50 | 2.26 s and 4.36 s | 2.63 and 4.79 | ~0.38 + 0.43 s |
| 12-21 11:56:25 | 2.68 and 4.80 | 3.02 and 5.19 | ~0.34 + 0.39 s |
| 12-22 15:24:58 | 2.66 | 3.98 | ~1.32 s |
| 12-22 16:22:42 | 2.56 | 3.82 | ~1.26 s |
Each time "fast recover ok" is followed at once by "DXGI factory not current" -> full rebuild anyway. In the last two the useless fast recover alone took 817 and 733 ms. `reduplicate_in_place` never asks `factory->IsCurrent()`.
Likely the monitor waking up: we wake it ourselves at stream start (`wake_display`, src/host/meridiandesk_host.cpp:331-349, 377) and wait only 300 ms; one of these sessions reported 0 displays one second before the stream. Sessions that start minutes after the previous one never show it; but not every session after a long idle time does (12-22 10:59 did not).
Also open: `release_snapshot` ACCESS_LOST (display_vram.cpp:1760 -> display_base.cpp:422) goes to a full rebuild, not to fast recover.

---------------------------------------------------------------------------------------------------
## 7. 36,339 x "Failed to collect path source data or none was available!"

Printed at SUN/third-party/libdisplaydevice/src/windows/win_api_utils.cpp:314 whenever no display path is available (monitor off or unplugged). Reached through `enumAvailableDevices`. Two callers:
1. **Our poll**: src/host/meridiandesk_host.cpp:46 (10 s), `report_displays` 103-148, timer 284-286 -> `.list_displays` SUN/src/main.cpp:499-517 -> `display_device::enumerate_devices()`.
2. **Sunshine's revert retry**: every stream start with display configuration disabled calls `revert_configuration()` (SUN/src/display_device.cpp:851-854, 893-896) -> scheduler every 5 s (44, 710). In the lambda `tried_out_devices` starts EMPTY; with no monitor `available_devices` is empty too, so `available_devices == tried_out_devices` (738) returns before `revertSettings()` and the job never stops. `revertSettings()` would return Ok at once because nothing was changed (libdisplaydevice settings_manager_revert.cpp:26-30).

Rates in the log: 1.0 per 10 s before the session at 12-16 15:39:36 (1,890 lines), **3.0 per 10 s after it** (31,699 lines until 12-17 21:02), 1.0 per 10 s on 12-18 (2,100 lines). Split: ~15.2 k from our poll, ~21.1 k from the retry.

Fixes:
- `.list_displays` (main.cpp:499-517): take size and "primary" from Windows for each `platf::display_names` entry (`EnumDisplaySettingsW`, `GetMonitorInfoW`) and drop `enumerate_devices()`. The list itself comes from `platf::display_names`, so nothing is lost. It also fixes a side effect: with no path data a screen is reported as 0x0 and not primary; `applyNativeQuality` (src/app/session/sessionmodel.cpp:180-194) skips such a screen and the session starts with the default size instead of the native one [I].
- `revert_configuration_unlocked` (display_device.cpp:716-757): make `tried_out_devices` a `std::optional<StringSet>` so the first pass always calls `revertSettings()`.
Both are needed; the poll fix alone leaves the bigger half.

---------------------------------------------------------------------------------------------------
## 8. Options (order = value for "stutter")

1. Live bitrate change (section 2) + host-side controller fed by 0x5502, RFI/IDR and ENet RTT (section 4). The only thing that helps when the path is slower than the stream. Works on the Mac host too for the controller part; VideoToolbox needs its own set_bitrate or a rebuild.
2. Pace over part of the frame interval (section 3).
3. `meridiandesk-svc.exe` to ABOVE_NORMAL or HIGH during a session (src/svc; no code today, grep found none).
4. Fast recover: ask `factory->IsCurrent()` first (section 6).
5. Skip the dummy image when `images->peek()` is already true (video.cpp:2470-2479): up to 0.2 s sooner first picture on a still screen.
6. Both log fixes (section 7).
7. `qpc_time_difference` factor (section 1). Changes the pacing phase too (group start = present time), so test it alone.

## 9. Not known
- Reconfigure without IDR, upward on HEVC, and with split-frame on the RTX 5080: needs a prototype.
- Whether QSV's Reset produces an IDR.
- Which frame had 236 ms; the other host's log is missing.
- Why the path collapsed at frame 1513 (Wi-Fi, route change, policer): the client log does not say.
- What takes the capture away every 5 s, and what the 144 Hz display is.
- Whether skipping fast recover really saves the 0.7-0.8 s, or the rebuild would block just as long.
- GPU model and settings of the other Windows PC.
