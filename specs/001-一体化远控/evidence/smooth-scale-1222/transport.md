# Transport and congestion: what exists, what is broken, what to build

Tags: [V] read in code, log or probe by me. [C] computed from verified numbers. [S] result of my small simulation (a model, not a measurement).
[I] inference, not confirmed. [W] read on the web through a summarising fetch tool, so wording is second-hand; numbers were asked for explicitly.

Short paths
- MLC = F:/01_Project/Pr_RemoteControl/upstream/moonlight-qt/moonlight-common-c/moonlight-common-c/src
- MQ = F:/01_Project/Pr_RemoteControl/upstream/moonlight-qt/app
- SUN = F:/01_Project/Pr_RemoteControl/upstream/sunshine/src
- TS = F:/01_Project/Pr_RemoteControl/upstream/tailscale
- APP = F:/01_Project/Pr_RemoteControl/src

Nothing in the repo or on any machine was changed. My files here: transport.md, transport_burst.py, transport_paths.py, transport_corr.py,
transport_sim.py/.txt, transport_sweep.py/.txt. (The web tool also stored two PDFs in its own cache folder under the .claude folder.)

## 0. What matters most

1. The only network loss of the 100-minute Windows session (167 frames, 0.047 % = the "0.05 %" in the log) sits on four moments when the VPN
   had moved from the LAN IPv4 path to a public IPv6 path, or had left it 3 s before. Our own patch 0001 makes a public IPv6 path beat a LAN
   path without looking at latency. No bitrate control can repair that. Section 1.
2. Nothing in the product reacts to the network. Bitrate, FEC share and send speed are fixed for the whole session. The client has all the
   signals it needs already (section 2), the host has no way to change the bitrate (section 3).
3. The send speed is a constant 800 Mbit/s. A full 4K frame is 158 packets; the first 126 leave back to back. In the model a 100 kB buffer in
   front of a 100 or 200 Mbit/s link loses most big frames at that speed and none when the frame is spread over about 7 ms. Section 7.
4. The one big loss on the Mac (54 frames, 1 s) was a real capacity drop: about 55 Mbit/s sent, about 21 delivered. FEC of 20 % cannot help
   there, only a lower rate can. Section 1.
5. The MTU of 1420 is real but harmless: it is the IPv6 half of the Windows adapter, set by unmodified Tailscale code. Section 5.
6. Wi-Fi jitter of the Mac (first hop p90 36 ms, max 104 ms) is not a bitrate problem. The working tree already has an uncommitted fix
   (R-045, src/svc/guard/awdl.go). A delay-based rate loop needs a stall guard or it reads those gaps as congestion (section 7).

## 1. What the logs show

### 1.1 Windows client, 100 minutes, same LAN as the host (log starts 14:02:00)

Path of the peer that has a LAN path (service log, addresses replaced) [V]:
```
13:58:03.6  v6pub#59 -> v4lan#3
14:17:09.3  v4lan#3  -> v6pub#59
14:17:32.6  v6pub#59 -> v4lan#3
14:20:34.8  v4lan#3  -> v6pub#59
14:20:59.3  v6pub#59 -> v4lan#3      no further change in this session
```
Loss events of the stream (client log, session time added to 14:02:00) [V]:
```
14:17:21  unrecoverable frame 53527, next good 53530 (I)     frames 53512-53527 gone
14:17:23  frame 53649: 1+5=6 received < 23 needed, next good 53651 (I)
14:17:35  frame 54289: 15+2=17 received < 22 needed, next good 54303 (I)
14:20:54  unrecoverable frame 65925, next good 65928 (I)     frames 65823-65925 gone, about 1.7 s
14:20:57  connection status 1 (poor), 14:21:00 back to 0
```
Three of four outages fall into the 48 s on IPv6 (of about 6050 s), the fourth 3 s after leaving it.
Limits: that this peer is the streamed host is inferred (only peer with a LAN path, RTT 1 ms). The video direction is chosen by the host's
own service, whose log I do not have; it carries the same patch. This is a strong coincidence, not a proof.

Over the whole service log of this PC (12-11 to 12-22) that peer changed from LAN to public IPv6 79 times and back 79 times. Median stay:
79 s on IPv6, 65 s on LAN [V]. In the Mac's service log one peer shows 1509 such changes, with a median of 0 s on LAN: the LAN answer comes
first, then the IPv6 answer takes the path away [V].

Why (TS/wgengine/magicsock/endpoint.go:2112-2117, patch 0001) [V]:
```go
if pa, pb := isPublicIPv6(a.ap.Addr()), isPublicIPv6(b.ap.Addr()); pa != pb && !a.ap.Addr().IsLoopback() && !b.ap.Addr().IsLoopback() {
    return pa
}
```
It runs before the upstream scoring, which would give the private address 20 points plus its latency advantage.
A dead path is kept as the only path for up to 6.5 s (`trustUDPAddrDuration`, magicsock.go:4308; pings every 3 s, 4304); after that packets
go to all paths until another one answers.
The user asked for this preference on 2026-12-11. The specification (specs/001-.../spec.md:471-473) accepts it on a LAN because the detour
costs "a few tenths of a millisecond". The session above contradicts that assumption, so it is worth asking the user again.
Public IPv6 is not bad in general: the 192-minute 4K session had 0.00 % loss with 59 changes between two public IPv6 addresses [V].

### 1.2 Mac client, loss burst (transport_burst.py)

Frames 1513-1576, 54 of 64 bad. About 6459 packets sent, 2547 received = 39 %. About 55 Mbit/s sent and 21.5 delivered (60 fps spacing
assumed) [C]. The first seven frames were small and still lost 78 %, so this was not a big frame overflowing a buffer. Only public IPv6 paths existed.
20 % FEC repairs at most one packet in six. Recovery took one round trip after the link came back.

Start of another Mac stream: first key frame got 68 of 112 needed packets, frames 6-7 also lost, 31 % delivered, no path change [V].
That fits a start-up burst into a link that is not ready [I].

### 1.3 First Wi-Fi hop of the Mac (files in ../probe made by another agent)

Ping to its own router, n = 300: median 7.0, p90 36.2, p99 94.3, max 104.2 ms, no loss. Through the tunnel: median 10.6, p95 73.3 ms [V, labels inferred].
Known cause on macOS: AWDL, the AirDrop radio time-share. One published single-machine test shows 80-90 ms spikes every 1-2 s with it, 12 ms max without [W14].

### 1.4 Counters on this PC [V]

- `netstat -s`: 15.1 M UDPv4 and 15.2 M UDPv6 datagrams received, **0 receive errors** on both. Tunnel and network adapter: 0 discards, 0 errors.
  So the socket buffers of this PC are not where packets get lost. (That the counter includes full-buffer drops is my understanding of it [I].)
- During a 40 s sample the tunnel carried about 0 Mbit/s: no stream ran, so I have **no measurement of real screen-content bitrates**.
- meridiandesk.exe runs at normal priority class.

## 2. Q1: signals that exist

### 2.1 Client, per frame

`DECODE_UNIT` (MLC/Limelight.h:145-178, filled in VideoDepacketizer.c:470-552) [V]:

| field | meaning | clock |
|---|---|---|
| rtpTimestamp | capture time on the host, 90 kHz | host steady_clock |
| frameHostProcessingLatency | capture to just before FEC and sending, 1/10 ms; 0 = not provided or repeated frame | host |
| receiveTimeUs | first packet of the frame arrived | client |
| enqueueTimeUs | frame complete | client |
| frameNumber, frameType, fullLength | gaps = lost frames | |

The client can compute **one-way delay growth**, because a constant clock offset cancels out:
```
S = rtpTimestamp/90 + frameHostProcessingLatency/10      send start, host clock, ms
base = smallest (receiveTime - S) of the last 10 s
Q = receiveTime - S - base                                queue in front of this frame
U = (enqueueTime - S - base) / 16.7 ms                    share of a frame interval the link needed for the frame
```
U is what the NSDI'24 cloud-gaming paper calls bandwidth utilisation ratio [W1]. Above 1 the queue grows.
Host stamps: SUN/stream.cpp:1530 (`video_epoch = steady_clock::now()`), 1734 (90 kHz), 1589-1600 (latency header).
Conditions: skip frames with latency 0. **Mac hosts never set `frame_timestamp`** (no match in SUN/platform/macos), so every Mac-host frame looks
repeated: latency 0 and an RTP time equal to the end of the previous send (stream.cpp:1728-1731). There only arrival spacing and RTT are left.
RTP time wraps after 13.25 h.

`fullLength / (enqueueTime - receiveTime)` on frames of 40 packets or more is a capacity sample. It is capped by the host's send speed.

Only for damaged frames: `SS_FRAME_FEC_STATUS` (MLC/Video.h:57-70, big-endian): frameIndex u32; highestReceivedSequenceNumber,
nextContiguousSequenceNumber, missingPacketsBeforeHighestReceived, totalDataPackets, totalParityPackets, receivedDataPackets,
receivedParityPackets u16; fecPercentage, multiFecBlockIndex, multiFecBlockCount u8. Filled by `reportFinalFrameFecStatus`
(RtpVideoQueue.c:93-109) when FEC repaired a frame (346), when a frame was given up (598) and when a block was missing (644). Clean frames report nothing.

### 2.2 Client, per period

- RTT and variance: `LiGetEstimatedRttInfo` (ControlStream.c:1727-1747) from ENet, refreshed by a reliable ping every 100 ms (1424-1439).
- `LiGetRTPVideoStats` (Limelight.h:900-910): packetCountVideo, packetCountFec, packetCountFecRecovered, packetCountFecFailed, packetCountOOS,
  packetCountInvalid, packetCountFecInvalid. **packetCountVideo/Fec count announced packets, not received ones** (RtpVideoQueue.c:717-718), so packet loss cannot be read from it.
- Status callback (ControlStream.c:125-128, 471-515): lost *frames* over 3 s; 30 % at once or 15 % twice = poor, 5 % = okay. The app only shows an overlay (MQ/streaming/session.cpp:175-205).
- One-second statistics windows: MQ/streaming/video/ffmpeg.cpp:2118-2142. Only the session totals reach the log.

### 2.3 Host

- Loss statistics 0x0201: logged at verbose level only (SUN/stream.cpp:1181-1195), and the client does not send it to Sunshine.
- **0x5502 frame FEC status is sent by the client and thrown away**: the handlers are ping, start A, start B, loss stats, key frame, invalidate,
  input, encrypted (stream.cpp:1169-1242). An unknown type only writes a debug line (stream.cpp:742-748).
- ENet RTT per peer exists on the host too, unused.

### 2.4 Missing

Received-packet counter by RTP sequence, per-packet arrival time (only the first packet's time is kept, RtpVideoQueue.c:700), and any per-second log line.

## 3. Q2: how the client can tell the host a new bitrate

### 3.1 Control stream (recommended)

- Client: `sendMessageAndForget(type, len, payload, CTRL_CHANNEL_GENERIC, ENET_PACKET_FLAG_RELIABLE, false)` (ControlStream.c:846, used at 1430).
  Payload limit 256 bytes. Encryption is done for us: `encryptControlMessage` (548-591).
- Host: one more `server->map(0x5506, ...)` next to stream.cpp:1197. The handler raises a per-session mail event, like the invalidate handler at 1213.
- Old hosts: unknown type = one debug line, no disconnect [V] (`control_server_t::call`, stream.cpp:735-752, the same path after decryption).
- Old clients: unknown host message is freed silently (ControlStream.c:1023, 1296-1378).
- Support flag: the host already publishes `x-ss-general.featureFlags` (SUN/rtsp.cpp:930), the client stores it (MLC/RtspConnection.c:1145);
  used bits 0x01 and 0x02 (Limelight.h:1017-1018). Take a new bit.

Precedent [W2-W7]: the GPL-3.0 fork AlkaidLab/foundation-sunshine and its moonlight-common-c already ship this: type **0x5506**, 8 bytes, two little-endian
32-bit words: parameter type (2 = bitrate), value in kbit/s, accepted range 1-800000; sent reliable on the generic channel by `LiSendStreamBitrate(int kbps)`.
Using the same layout costs nothing and stays compatible. Its flag bit 0x4000 has a different meaning (host tells client the bitrate).
Do not use 0x5505-0x550E, 0x5510, 0x5515, 0x5516 (that fork) or 0x3000-0x3002 (Apollo [W8]) for something else. Our tree uses 0x5500-0x5504 (stream.cpp:61-79).

### 3.2 Our own gRPC channel

Existing twin: display switching. ipc.proto:46 -> src/svc/node/session.go:73 -> peer.proto SwitchDisplay -> admission/machine.go:203 -> node/admission.go:100 ->
hostctl Commands -> src/host/meridiandesk_host.cpp:217 -> SUN/main.cpp:480 -> `mail::switch_display`.

| | control stream | ipc + peer + hostctl |
|---|---|---|
| hops | 1 (UDP, already open) | 4 processes, TCP inside the tunnel |
| when packets get lost | ENet resends after RTT + up to RTT; next command replaces it | TCP retransmission stalls, typically 200 ms and more [I], just when the command matters |
| code | about 25 lines in moonlight-common-c, about 15 in stream.cpp | 3 proto changes, Go in both services, admission rules, host client |
| old peers | ignored; needs a flag | UNIMPLEMENTED error tells you |
| works with Moonlight on iPhone | not needed, harmless | no |

Use the control stream for the rate. Use gRPC, if at all, for a setting such as "automatic bitrate on/off".

### 3.3 The host side is the real work

No reconfigure call exists in nvenc, video.cpp or avcodec code [V, grep]. The natural place to apply a new rate is the loop in `encode_run`
(SUN/video.cpp:2484-2496), which already polls invalidate and key-frame events before every frame.

What each encoder can do:
- NVENC (`nvenc_base`): `nvEncReconfigureEncoder` can change the bitrate in a running session [W9]. **Key-frame trap:** OBS [W10] and FFmpeg [W11] set
  resetEncoder = 1 and forceIDR = 1 on every bitrate change. foundation-sunshine's `nvenc_base::set_bitrate` does so only for HEVC *increases*; decreases and
  other codecs go without a key frame [W5]. NVIDIA's guide asks for a key frame on resolution changes and says nothing about bitrate [W9]. We stream HEVC.
  Test on real hardware whether an HEVC increase works with both flags at 0. Until then: step up rarely and in big steps.
  VBV must follow: it is bitrate / fps today (nvenc_base.cpp:279-284).
- FFmpeg x264, QSV, NVENC wrappers: writing `bit_rate`, `rc_max_rate`, `rc_min_rate` is accepted by foundation-sunshine as working; everything else is rebuilt [W6].
- VideoToolbox (Mac host) through FFmpeg: the bitrate is read only when the session is created [W12]. A change means a new encoder session and a key frame, or a patched FFmpeg.
- A new encoder after a display switch starts from `config.monitor.bitrate` again, so the current target must live in the session, not in the encoder.

## 4. Q3: FEC

- 20 % by default (SUN/config.cpp:819, range 1-255 at 1794), one value for the host, read **every frame** (stream.cpp:1602).
- The client reads the percentage from every packet header (RtpVideoQueue.c:710-711), so it may change **between frames**. It must not change inside a frame
  (comment at MLC/SdpGenerator.c:248-251).
- Parity per block = max(ceil(data x pct / 100), minimum), minimum 2 from the client (SdpGenerator.c:211). In `fec::encode` (stream.cpp:858-864) that means frames of
  up to 10 data packets always get 2 parity packets: 1 packet -> 3 on the wire (200 %), 5 -> 7 (40 %). Cheap for cursor and typing: any two packets may be lost.
- At most 4 blocks, 255 shards each: 212 data packets per block at 20 %. Bigger frames get no FEC (stream.cpp:1621-1633).
- The share is taken out of the bitrate once, at session start: rtsp.cpp:1264-1275. 80 -> 80 x 0.8 - 0.2 audio - 0.5 = 63.3 Mbit/s for the encoder.
  A live FEC change must change the encoder rate with it.
- On the wire the "80 Mbit/s" setting is 63.3 x 1.2 x 1152/1008 = **86.8 Mbit/s** over IPv6 (85.3 over IPv4) [C].
- In the logged sessions loss came as blackouts (0-39 % delivered), where FEC is useless. How often FEC repaired something is not logged: unknown.

## 5. Q4: packet size and MTU

- MQ/streaming/session.cpp:1680-1711: default 1392 (1691); own setting wins; VPN reachability -> STREAM_CFG_REMOTE and **1024** (1701-1705).
  Reachability VPN is decided in nvcomputer.cpp from the adapter type or an MTU below 1500 (395-404). 1280 and 1420 both end at 1024.
  The 1024/1184 caps in MLC/Connection.c:398-422 only apply to STREAM_CFG_AUTO.
- Sizes for 1024 [C]: 1008 picture bytes; UDP payload 1040; inner IPv4 packet 1068; padded to 1072; WireGuard 1104; on the wire 1132 (IPv4) or 1152 (IPv6).
  Nothing fragments, neither inside (1280) nor outside. 1392 would give an inner packet of 1436 and two fragments per packet.
- Room for improvement: 1232 (a multiple of 16) gives an inner packet of 1276 <= 1280 and 1360 on the wire over IPv6, the size magicsock itself logs ("mtu=1360").
  17 % fewer packets. Valid only while the stream address inside the tunnel is IPv4 (an IPv6 inner header would make 1296).
- Video is not encrypted twice: the tunnel ranges count as LAN (SUN/network.cpp:29-46) and `lan_encryption_mode` defaults to never (config.cpp:821).
  So the 32-byte encryption header does not apply either.

The 1420 [V]: this PC shows IPv4 NlMtu 1280 and IPv6 NlMtu 1420. TS/wgengine/router/osrouter/ifconfig_windows.go:
```go
// IPv4, line 61-68:  iface.NLMTU = mtu - 80;  then lowered to tun.MTU() if that is smaller   -> 1280
// IPv6, line 84-87:  iface.NLMTU = mtu - 80;  only raised to 1280, never lowered to tun.MTU() -> 1500 - 80 = 1420
```
`configureInterface` first sets both to 1280 (474-475, 493); `monitorDefaultRoutes` overwrites them when the MTU of the default route changes later.
That is why some runs log 1280 and others 1420: Qt reports the adapter-level value. It is upstream code, not our patch. Effect: only IPv6 packets inside the
tunnel larger than 1280 would be handed to a 1280-byte tunnel. Our video uses IPv4 and 1068 bytes. Cosmetic for streaming; a small upstream bug.

## 6. Q5: receive side

| | Windows | macOS |
|---|---|---|
| video socket buffer asked for | 2048 x 1040 = 2,129,920 B (VideoStream.c:35, 331) | same; the system limit may cut it; the real size is only logged in debug builds (PlatformSockets.c) |
| reads | one recvfrom and one malloc per packet (VideoStream.c:125-236) | same |
| receive and decode thread priority | default: `CreateThread(NULL, 0, ...)` (Platform.c:242) | default: `pthread_create` with a plain attribute (302), no QoS class |
| low-latency mode | timer 1 ms, WLAN media streaming mode | nothing |
| tunnel socket buffers | 7 MB each way (magicsock.go:90) | same |
| tunnel device | wintun, 8 MiB ring (tun_windows.go:87), **one packet per call** (140-188), silent drop when full (210) | utun, one read/write per packet (tun_darwin.go:208-249) |
| UDP batching, GSO, GRO | none: batch size 128 on Linux only, 1 elsewhere (magicsock.go:3618-3626; net/batching/conn_default.go) | none |
| tunnel process | service, default priority | LaunchDaemon **without ProcessType** (service_darwin.go:84-113) |

- Apple's man page: without ProcessType the system applies light resource limits and throttles CPU and I/O; Interactive has none [W13]. Every video packet of the
  Mac passes through this process. Effect not measured.
- Host sending: Windows hands 63 packets at a time to the tunnel with UDP segmentation (misc.cpp:1447-1548); a Mac host sends one packet per call (misc.mm:424-522).
- A 4K frame of 158 packets needs about 180 kB. 2 MB socket and 8 MB ring hold more than ten such frames, so the burst fits; with 0 receive errors on this PC
  nothing points to these buffers. The tight spot is the network: the 86.8 Mbit/s need 14.6 ms per full frame on a 100 Mbit/s link and 7.3 ms at 200 [C].

## 7. What the numbers should be: a small model [S]

transport_sim.py: 60 fps sender, FIFO link with a byte limit, bursts of 3 s where every frame fills the encoder cap, 30 fps of small frames in between, 2 minutes, 3 seeds.
Worst case by design: real scrolling may not fill every frame.

| link | today: 80 fixed, 800 Mbit/s bursts | same bitrate, paced 2.5x | loop + pacing |
|---|---|---|---|
| 200 Mbit/s, 1 MB buffer | 0 lost, p95 14.8 ms | same | same, stays at the cap |
| 100 Mbit/s, 100 kB buffer | **1731 frames lost per minute, 46 % frozen** | **0 lost**, p95 20.9 | 0 lost, stays at the cap |
| 60 Mbit/s | 1580 lost, 44 % frozen | 1580 lost | **0 lost**, 33 Mbit/s, p95 21.2 |
| 30 Mbit/s | 1704 lost | 1704 lost | 3 lost, 18 Mbit/s |
| 100, for 1 s every 20 s only 20 | 50 lost, 1.4 % frozen | 49 lost | **8 lost, 0.28 % frozen**, 36 Mbit/s |
| Wi-Fi 300 with 45 ms gaps twice a second | 0 lost, p95 39 ms | same | same, 57 Mbit/s |
| same, loop without stall guard | | | collapses to the 10 Mbit/s floor |
| path hop, +60 ms from then on | 0 lost | same | 58 Mbit/s with the rebase rule, 48 without |
| 0.5 s outage every 40 s | 33 lost | 33 | 33 (nothing helps) |

Lessons
1. Pacing first. A loop without pacing cuts the bitrate to 22 Mbit/s on the shallow-buffer link where pacing alone needs no cut.
2. Spread: 1.5x survives a 64 kB buffer, 2.5x a 100 kB one. Price on a gigabit LAN for a full frame: +3.3 ms at 2.5x, +6.4 ms at 1.5x. Skip pacing when capacity is above 500 Mbit/s.
3. Stall guard and rebase rule are not optional.
4. Factor 0.7-0.85 on the received rate behaves alike; 0.95 loses 40 % more frames in the drop scenario.
5. The rows "step x1.08" in transport_sweep.txt never step up because the model demands steps above 10 %; ignore them.

## 8. Proposed loop

Client decides, host obeys. Pure logic in a new file APP/app/session/ratecontrol.{h,cpp} so that it can be tested; upstream files keep hooks only (docs/standards/upstream.md).

Inputs per frame from DECODE_UNIT in `FFmpegVideoDecoder::submitDecodeUnit` (ffmpeg.cpp:2095): Q, U, bytes, gaps in frameNumber. Received rate over 150-300 ms.

| rule | condition | action |
|---|---|---|
| start | new stream | 30 Mbit/s at 4K, 20 at 1440p, 12 at 1080p, or 0.8 x the last good value for this device; never above the user's setting |
| overuse | U > 1 in 3 frames in a row **and** Q is not falling by more than half a frame interval per frame (stall guard) | target = min(0.95 x target, 0.8 x received picture rate) |
| loss | a frame could not be completed | target = min(0.7 x target, 0.8 x received rate) |
| outage | whole frames missing, then Q < 20 ms at once | keep the target; this is a path problem |
| path change | Q > 10 ms, three frames equal within 4 ms, no loss | reset base, change nothing |
| pause | after any cut | 600 ms without another cut |
| up | 5 s since the last change, at least 20 frames of 60 % of the cap or more in the last 5 s, their 80th percentile of U below 0.65 | target x min(1.5, 0.75 / U) |
| failed up | cut within 10 s after a step up | waiting time doubles: 5, 10, 20, 40, at most 60 s |
| floor | | 6 Mbit/s 1080p, 8 at 1440p, 10 at 4K |
| send | change of 3 % or more down, 10 % or more up | 0x5506, reliable |

"At least 20 big frames" matters for screen content: an idle screen says nothing about capacity, so there is no growth and no reset while idle.
Up steps are few and large because each may cost a key frame on HEVC.
With pacing at 2.5x, U cannot fall below 0.4; that is why the threshold is 0.65.
Fallback for Mac hosts (no time stamps): RTT minus its 10 s minimum in place of Q, loss rules unchanged.

Host:
- pacing in `videoBroadcastThread`: replace the constant at stream.cpp:1664 by packets per ms from `clamp(2.5 x wire target, frame in at most half the interval, 800 Mbit/s)` and
  lower the batch at 1670-1674 from 63 to about 16 packets when pacing (0.7 ms apart).
- 0x5506 -> new `mail::bitrate` event -> `encode_run` -> `encode_session_t::set_bitrate(kbps)` (new virtual, video.h:424) -> `nvenc_base::set_bitrate`.

## 9. What others do [W]

| project, licence | signals | rules |
|---|---|---|
| WebRTC GCC draft [W15] | delay gradient, loss | overuse if the filtered gradient exceeds 12.5 ms (adaptive 6-600, K_u 0.01, K_d 0.00018) for 10 ms; cut to 0.85 x received rate; +8 %/s far from the limit, about half a packet per response time near it (RTT + 100 ms); cap 1.5 x received; loss < 2 %: x1.05, 2-10 %: hold, > 10 %: x(1 - 0.5 p); 5 ms pacing bursts |
| libwebrtc (BSD) [W16-W19] | trend line, acknowledged rate | 0.85; +8 %/s; not twice within one RTT (10-200 ms); threshold gains 0.0087 / 0.039; loss cut every 300 ms + RTT, raise every 1 s; pacing 1.1x with feedback, 2.5x without |
| SCReAM v2 draft [W20] | queue delay, loss | queue target 60 ms; loss x0.7; pacing headroom 1.5; cuts the rate when the send queue exceeds a quarter frame |
| Pudica, NSDI'24 [W1] | U per frame, 10 s minimum | smoothed over 200 ms; below 0.85: x(1 + 0.3 (0.925 - U)/U); above: small add and 5 % cut; one frame > 1: next frame -15 %; three > 1: below received rate and drain in 200 ms; recovery straight to the received rate; pace 1.25 / U. 57,000 sessions, 60 fps, 50 Mbit/s cap: stalls over 100 ms 0.07 % wired, 2.5 % Wi-Fi. 35.5 % of Wi-Fi users had 5 or more capacity drops of over 50 % per minute. Frames later than 100 ms drive users away much more than average delay below 40 ms |
| foundation-sunshine (GPL-3.0) [W2-W7] | loss % reported over HTTP | > 5 %: x0.7 at once; 2-5 %: x0.9; < 0.5 % five times: x1.05; every 3 s; no delay signal. Pacing at 80 % of the bitrate, a frame in at most 50 % of its interval. FEC chosen per frame for a failure chance of 0.1 %, client report every second, falls back to the host value after 3 s |
| Apollo (GPL-3.0) [W8, W21] | none | request open since 2025, not built; same 800 Mbit/s pacing as ours |
| RustDesk (AGPL-3.0) [W22] | delay above base | bitrate every 3 s: x0.95 below 200 ms, x0.9 below 300, x0.85/0.7 below 500, x0.8/0.5 above; up x1.15 below 50 ms, only if the screen is moving; frame rate drops too |
| ALVR (MIT) [W23] | network latency, frame size | rate = frame bits x factor / latency, once a second |
| Chromium remoting (BSD) [W24] | WebRTC estimate | quantiser 10-50, refines a still picture until 10, treats 300,000 more changed pixels as a "big" frame |

Licences: our two forks are GPL-3.0, so GPL-3.0 code from foundation-sunshine could be reused with attribution; RustDesk's AGPL code should not be copied into them without
a licence decision; algorithms and constants are facts. A Netflix patent (US 12,438,813) claims capacity estimation from receive durations of packet groups [W25]; not assessed.

## 10. Order I would build it in

1. Decide patch 0001 on a LAN (user decision). `betterAddr`: apply the IPv6 rule only when the other path is not private or link-local. Tests in magicsock_test.go change with it.
2. One log line per 10 s and per event on the client: loss, FEC repairs, Q median/p95, U p80, RTT, received rate, target. Without it none of this can be judged.
3. Pacing from the target, 2.5x, off above 500 Mbit/s.
4. 0x5506 + `set_bitrate` + the loop.
5. Small ones: ProcessType Interactive for the Mac daemon, thread priority in `PltCreateThread`, frame time stamps in the Mac capture, packet size 1232, FEC 10 % when clean.

## 11. Not known

- Host-side logs of the two bad sessions. They would show which path the video took and whether sends failed.
- Whether HEVC on NVENC can raise the bitrate without a key frame. Needs a test on a real card.
- Real bitrates while scrolling or dragging, and how often FEC repairs a frame. Neither is logged.
- Buffer sizes on the user's paths. The gain of pacing for this user is therefore modelled, not shown.
- On the Mac (read-only commands, not run by me): `sysctl kern.ipc.maxsockbuf net.inet.udp.recvspace`; `netstat -s -p udp` (full socket buffers);
  `launchctl print system/<label>` (spawn type); `ps -o pri,nice -p <pid>`.
- Effect of ProcessType on tunnel latency.
- CPU cost per packet of the tunnel on Windows and macOS.

## 12. Sources

W1 https://www.usenix.org/system/files/nsdi24-wang-shibo.pdf (text of pages 3-10 read directly)
W2 https://github.com/AlkaidLab/foundation-sunshine (licence) , src/stream.cpp
W3 .../src/streaming/dynamic_param_protocol.h
W4 .../src/streaming/abr.cpp, abr.h
W5 .../src/nvenc/common_impl/nvenc_base.cpp
W6 .../src/video.cpp , .../src/streaming/bitrate.cpp , fec.cpp , video_pacing.h , video_ccfb.h
W7 https://raw.githubusercontent.com/qiin2333/moonlight-common-c/mic/src/ControlStream.c , Video.h
W8 https://raw.githubusercontent.com/ClassicOldSong/Apollo/master/src/stream.cpp
W9 https://docs.nvidia.com/video-technologies/video-codec-sdk/13.0/nvenc-video-encoder-api-prog-guide/index.html
W10 https://raw.githubusercontent.com/obsproject/obs-studio/master/plugins/obs-nvenc/nvenc.c
W11 https://raw.githubusercontent.com/FFmpeg/FFmpeg/master/libavcodec/nvenc.c
W12 https://raw.githubusercontent.com/FFmpeg/FFmpeg/master/libavcodec/videotoolboxenc.c
W13 https://keith.github.io/xcode-man-pages/launchd.plist.5.html
W14 https://adamlovattdevops.github.io/awdl-latency-killer/
W15 https://datatracker.ietf.org/doc/html/draft-ietf-rmcat-gcc-02
W16 https://webrtc.googlesource.com/src/+/refs/heads/main/modules/remote_bitrate_estimator/aimd_rate_control.cc
W17 .../modules/congestion_controller/goog_cc/trendline_estimator.cc
W18 .../goog_cc/send_side_bandwidth_estimation.cc
W19 .../goog_cc/goog_cc_network_control.cc
W20 https://datatracker.ietf.org/doc/html/draft-ietf-ccwg-rfc8298bis-screamv2-01
W21 https://github.com/ClassicOldSong/Apollo/issues/399
W22 https://raw.githubusercontent.com/rustdesk/rustdesk/master/src/server/video_qos.rs
W23 https://raw.githubusercontent.com/alvr-org/ALVR/master/alvr/server_core/src/bitrate.rs
W24 https://chromium.googlesource.com/chromium/src.git/+/main/remoting/protocol/webrtc_video_encoder_wrapper.cc
W25 https://patentsgazette.uspto.gov/week40/OG/html/1539-1/US12438813-20251007.html
