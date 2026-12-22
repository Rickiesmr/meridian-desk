# Control plane and toolbar: where "display scale" and "adaptive bitrate" would go

All paths are relative to F:/01_Project/Pr_RemoteControl. NODE = src/svc/node.
Line numbers are for the working tree on 2026-12-22 about 17:00 (HEAD daf3335, VERSION 0.1.49, plus uncommitted work, see section 1).

- [V] read in the code or seen in a read-only probe
- [I] inference from verified code, not run
- [P] proposal

Nothing in the repo or on any machine was changed. Files written: this one and control-plane-agentcpu.py (sums session time from the service log).

## 0. What matters most

1. "Switch display" is the right template for "display scale": 5 processes, same session check, already open to direct sessions. But it is
   fire-and-forget: the user is told "switched" although nobody checks that the host did it. Scale needs an answer, so copy the wait pattern of the
   iPhone PIN (`SubmitPairingPin` / `PairingFinished`, NODE/pairing.go:70-145) and not only `SwitchDisplay`.
2. The host does not re-list displays while somebody is streaming, and the controller keeps the list it had when the session started. A changed
   scale would stay invisible for the whole session unless the result travels back through the session stream.
3. Direct (connection code) sessions get no display list, no host OS and no host version. Besides hiding the display menu this very likely gives the
   wrong pointer mode and key swap when the host is a Mac (section 4.3). Small separate fix, option A0.
4. No admission event is needed, so the state-machine model check does not have to be repeated. All three contracts have free numbers; only additions.
5. Toolbar: put the scale into the display panel (`DisplayMenu.qml`). `StreamToolbar.qml` has exactly 200 lines and 200 is the limit. A 9-step
   drop-down does not fit into the small toolbar window; list the steps inline.
6. Adaptive bitrate needs no new contract message. The setting can travel in the launch request exactly like `meridiandesk_cursor=local`.
   Status is not available in src/app at all today; it exists only inside moonlight.
7. The collapsed toolbar keeps a hidden endless animation running for every direct-link session. One-line fix, effect not measured.
8. Another session has uncommitted work (R-045) in the same files. `Settings` field 9 and number R-045 are taken.

## 1. State of the tree [V]

Uncommitted (git status): ipc.proto, ipc.pb.go, NODE/{admission,direct,ipc,node,reconnect}.go, config/store.go + test, cmd/meridiandesk-svc/real.go,
new guard/awdl*.go, NODE/airdrop*.go. Topic R-045: pause the AirDrop interface awdl0 on a Mac while a session runs (its spikes every 0.5 s hit Wi-Fi).
- `ipc.Settings` 9 = `pause_airdrop` (src/protocol/ipc.proto:556). Free from 10.
- R-044 is used nowhere in the repo (grep over md, go, proto, json, qml, cpp). It may be reserved by the other session: ask before using it. Else R-046.
- `pause_airdrop` is not yet in docs/system/data-dictionary.md, glossary or spec (grep = 0), so `tools/check/data_dict.py` should fail right now [I].
- It adds `n.sessionsChanged()` in `handleLocked` (NODE/admission.go:48) and `dropOutgoing` (NODE/ipc.go:182-188): merge conflicts with feature A are likely there.
- `CHANGELOG.md` does not exist although docs/standards/git-release.md:28 asks for it.

## 2. Question 1: the way out, hop by hop [V]

| # | process | file:line | what happens | check |
|---|---|---|---|---|
| 1 | UI | src/ui/session/DisplayMenu.qml:20-30 | one button per display, `onClicked: root.picked(modelData.index)` :28 | - |
| 2 | UI | src/ui/session/ToolbarPanels.qml:83-91 | forwards as `displayPicked` (signal :37) | - |
| 3 | UI | src/ui/session/StreamToolbar.qml:154-157 | closes the panel, `displaySwitchRequested(index)` (signal :41) | button exists only when `displays.length > 1` (:125) |
| 4 | UI | src/ui/session/SessionLayer.qml:73 | `SessionModel.switchDisplay(index)` | - |
| 5 | UI (C++) | src/app/session/sessionmodel.cpp:577-602 | `ipc().SwitchDisplay(req)`; on success `m_display = index` :594, notice "已切到%1" :598 | phase is Streaming, index differs :578 |
| 6 | controller service | NODE/session.go:73-78 `ipcServer.SwitchDisplay` | adds a fresh request id, `n.forward` | none for the caller: any local program that may use the pipe; the session id is the credential |
| 7 | controller service | NODE/ipc.go:296-313 `forward` | new connection per call `dialPeer` :303 | `n.outgoing[rid]` exists, else NOT_IN_SESSION. Does not look at `granted`. Every gRPC error becomes UNAVAILABLE :308-311 |
| 8 | host service | NODE/session.go:82-107 `peerServer.SwitchDisplay` | request id once (`n.switches` :89-91, :102), known index :92-98 | `sameCaller` (NODE/peer.go:151-160): live RequestControl stream with this id and same source address |
| 9 | host service | src/svc/admission/machine.go:199-204 | stores the display for later restarts, emits `SwitchDisplay` | InSession or Grace, same id |
| 10 | host service | NODE/admission.go:100-101 | `cmdSubs.send(HostCommand.switch_display_index)` | none: zero subscribers = nothing sent, still success |
| 11 | host process | src/host/meridiandesk_host.cpp:215-219 | index to capture position `capture_position` :394-409, then `cb.switch_display(pos)` | unknown index is ignored without a word |
| 12 | host process | upstream/sunshine/src/main.cpp:480-482 | raises `mail::switch_display` | - |
| 13 | host process | upstream/sunshine/src/video.cpp:1744-1748, 1762-1823 | capture is torn down and rebuilt on the other display | index clamped :1805-1807 |

At stream start the same display is taken from `AuthorizeStreamReply.display_index`: upstream/sunshine/src/nvhttp.cpp:1396-1398.

Core of hop 7 and 8:

```go
// NODE/ipc.go:296-313
o, ok := n.outgoing[rid]            // not found -> NOT_IN_SESSION
conn, err := n.dialPeer(o.addr)     // new connection for every call
ack, err := call(peerpb.NewPeerClient(conn))
if err != nil { return &ipcpb.Result{Code: "UNAVAILABLE"}, nil }   // also hides Unimplemented = "other side too old"
return &ipcpb.Result{Code: ack.Code}, nil
```

## 3. Question 1: the way back [V]

1. src/host/meridiandesk_host.cpp:46 `displays_poll = 10s`, timer :284-286, first report when subscribed :241.
2. `report_displays` :103-148: fresh thread on Windows :108-114, stops when the list is `nullopt` :118-120, sends only when something changed :121-126.
3. The list comes from upstream/sunshine/src/main.cpp:499-517. First line: `if (rtsp_stream::session_count() > 0) return std::nullopt;` (:500-502).
   So **"every 10 s" is true only while nobody is streaming**. Reason given in the header: listing tries a desktop duplication (meridiandesk_host.h:46-48).
4. NODE/session.go:62-70 `ReportDisplays` stores `n.displays`, `pushStatus()` (NODE/node.go:354-359).
5. `displaysLocked` NODE/session.go:49-59 copies the fields **one by one** (:56) and makes the name "显示器 N（主）"; goes into `statusLocked` NODE/admission.go:140.
6. Other computers get it through `WatchStatus` (NODE/peer.go:70-81), controller side `watchStatus` :342-368, `liveRow` :452-471 copies again one by one (:462-465).
7. ipc `WatchDevices` -> src/app/devices/devicesmodel.cpp:228-235 `displayList` (third copy) -> :271.
8. src/app/session/sessionmodel.cpp:226 `m_displays = device.value("displays")` in `start()`: **a snapshot at connect**, never refreshed.

A new field must be added at all three copy places, otherwise it silently disappears.

## 4. Question 1: which rules apply

### 4.1 Summary [V]

| question | answer | where |
|---|---|---|
| who may call it on the controller | any local program that is allowed on the pipe; no "at the console" check | NODE/session.go:73-78 has no `n.danger(ctx)`; compare `SubmitPairingPin` NODE/pairing.go:107 |
| who may call it on the host | only the current controller: session id + source address of the running RequestControl stream | NODE/peer.go:151-160 |
| guests, shared computers | yes, same as own computers; no person check | same |
| only during a session | yes, InSession or Grace (60 s reconnect window), but `sameCaller` fails while the RequestControl stream is broken | machine.go:199-204, peer.go:158-159 |
| direct sessions | yes, `SwitchDisplay` is on the allow-list; every other method gets PermissionDenied | NODE/direct.go:47-57, 132-143 |
| identity in direct mode | only the source IPv6 address is compared in `sameCaller` | NODE/direct.go:247-261, peer.go:151-160 |
| other side has a different major version | already refused at Connect | NODE/ipc.go:163-165 |
| other side is older but same major | gRPC Unimplemented, shown as "连不上那台电脑" | NODE/ipc.go:308-311 |
| controller is itself being controlled by a guest | refused at Connect only | NODE/ipc.go:159-161 |

### 4.2 Better patterns that already exist [V]

- Too old: `status.Code(err) == codes.Unimplemented -> VERSION_TOO_OLD` with the first version as detail: NODE/fileshelf.go:79-85, fileshelf_reverse.go:53-59, sendfile.go:127-135.
  grpc-go answers an unknown method before the interceptors run (v1.85.0 server.go `handleStream`), so an old **direct** host also answers Unimplemented and not
  PermissionDenied [V by reading the library]. NODE/peername.go:51-66 retries with the old service name and returns the first Unimplemented if both fail.
- Session check without a new admission event: `cur, ok := n.adm.Session(); string(cur.Addr) != addr` in `OfferFiles`, NODE/fileshelf.go:135-141.
- Controller check that the session was granted and not closed: fileshelf.go:64-69 (`!ok || !o.granted || o.quit`).
- Wait for an answer of the host process: `SubmitPairingPin` + `PairingFinished`, NODE/pairing.go:70-145:

```go
wait := make(chan string, 1)
n.pinWait[ask.id] = wait
n.cmdSubs.send(&hostctlpb.HostCommand{Command: ...})
n.mu.Unlock()
select {
case code := <-wait:                     return &ipcpb.Result{Code: code}, nil
case <-time.After(timing.PairingReply):  return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
case <-ctx.Done():                       return nil, ctx.Err()
}
```

### 4.3 Direct sessions know almost nothing about the host

[V] `connectDirect` (NODE/direct.go:304-356) does a TLS preflight and then RequestControl; it never calls Hello. The app gets only
`{linkKind: "direct"}` (src/app/session/sessionmodel.cpp:207-212). Therefore in `start()`:
- `m_displays` is empty: no display menu although the call is allowed, `applyNativeQuality()` (:180-194) finds nothing and the saved default (1080p) is used;
- `m_hostIsMac = false` (:222) and `m_hostDrawsNoCursor = false` (:225).

[I] What follows from that (from the code, not tested):
- Mac host: Sunshine never draws the pointer (`capturesCursor = NO` av_video.m:240, `showsCursor = NO` :295) and the client hides its own pointer over the picture
  because `meridiandeskLocalCursor` is false (sessionmodel.cpp:381, moonlight input.cpp:35, mouse.cpp:166). Nobody draws a pointer.
- Mac host: Ctrl/Command swap is `m_hostIsMac != clientIsMac` (sessionmodel.cpp:390): wrong for Mac to Mac and for Windows to Mac.
- Windows host 0.1.41+: pointer is drawn into the video and lags with it, although the host could leave it out.

`Hello` is allowed on the direct entry (direct.go:48) and carries os and app_version (peer.proto HelloReply 5 and 2), so the fix needs no peer change for these two.

Way from host to a direct controller: the host cannot dial back (`DIRECT_ONE_WAY`, NODE/session.go:140-143), WatchStatus and GetStatus are not allowed.
**The only channel that works for tailnet and direct is the RequestControl stream**: `ControlUpdate` -> `ConnectUpdate`, and `Allowed` -> `Grant`.

## 5. Question 2: messages

### 5.1 Free numbers [V]

| file | message | used | free from |
|---|---|---|---|
| hostctl.proto:123-133 | HostCommand oneof | 1-3 | 4 |
| hostctl.proto:164-167 | Displays | 1 | 2 |
| hostctl.proto:170-179 | Display | 1-4 | 5 |
| hostctl.proto:61-80 | AuthorizeStreamRequest / Reply | 1-4 / 1-3 | 5 / 4 |
| peer.proto:157-168 | Display | 1-5 (5 = name) | 6 |
| peer.proto:123-140 | Status | 1-8 | 9 |
| peer.proto:171-189 | ControlRequest | 1-7 | 8 |
| peer.proto:192-206 | ControlUpdate oneof | 1-5 | 6 |
| peer.proto:227-237 | Allowed | 1-4 | 5 |
| peer.proto:309-316 | SwitchDisplayRequest | 1-3 | 4 |
| peer.proto:378-381 | Ack | 1 | 2 |
| ipc.proto:215-226 | Display (own numbering, 3 = name) | 1-5 | 6 |
| ipc.proto:279-307 | ConnectUpdate | 1-12 | 13 |
| ipc.proto:326-335 | Grant | 1-4 | 5 |
| ipc.proto:167-212 | Device | 1-22 | 23 |
| ipc.proto:344-349 | SwitchDisplayRequest | 1-2 | 3 |
| ipc.proto:436-458 | HostEvent oneof | 1-8 | 9 |
| ipc.proto:537-557 | Settings | 1-9 | 10 |

### 5.2 Drafts [P]

Every message and field needs a Chinese comment (buf lint COMMENTS). Each package gets its own copy, as `Display` has today. Do not name a field `id`: QtProtobuf
renames it to `id_proto` (devicesmodel.cpp:241). A oneof cannot hold a repeated field, so the list needs a wrapper message.

```proto
// all three files
message DisplayScale {
  uint32 percent = 1;             // Windows: 100, 125, 150 ...; 0 on a Mac
  uint32 looks_like_width = 2;    // Mac: "looks like" size in points; 0 on Windows
  uint32 looks_like_height = 3;
}

// hostctl.proto
message Display { ...  DisplayScale scale = 5;  DisplayScale recommended_scale = 6;  repeated DisplayScale scale_steps = 7; }
message HostCommand { oneof command { ...  SetDisplayScale set_display_scale = 4; } }
message SetDisplayScale { string request_id = 1; uint32 display_index = 2; DisplayScale scale = 3; }
rpc DisplayScaleFinished(DisplayScaleResult) returns (Empty);
message DisplayScaleResult { string request_id = 1; string code = 2; Display display = 3; }   // display = what the system really uses now

// peer.proto
message Display { ...  DisplayScale scale = 6;  DisplayScale recommended_scale = 7;  repeated DisplayScale scale_steps = 8; }
rpc SetDisplayScale(SetDisplayScaleRequest) returns (Ack);
message SetDisplayScaleRequest { string request_id = 1; uint32 display_index = 2; string session_request_id = 3; DisplayScale scale = 4; }
message DisplayList { repeated Display displays = 1; }
message ControlUpdate { oneof update { ...  DisplayList displays = 6; } }
message Allowed { ...  repeated Display displays = 5; }

// ipc.proto
message Display { ...  DisplayScale scale = 6;  DisplayScale recommended_scale = 7;  repeated DisplayScale scale_steps = 8; }
rpc SetDisplayScale(SetDisplayScaleRequest) returns (Result);
message SetDisplayScaleRequest { string request_id = 1; uint32 display_index = 2; DisplayScale scale = 3; }
message DisplayList { repeated Display displays = 1; }
message ConnectUpdate { oneof update { ...  DisplayList displays = 13; } }
message Grant { ...  repeated Display displays = 5;  string app_version = 6;  string os = 7; }
```

Why a value (150) and not a step number: steps move when the resolution changes; a value can be checked against the list and refused.
Empty `scale_steps`, or fewer than two, means "do not show the control": old host, unknown, custom scaling, nothing to choose.

Smaller variant if only Windows is done first: three plain numbers (`scale_percent`, `recommended_scale_percent`, `repeated scale_percents`). It would have to be
extended for the Mac later; numbers cannot be reused.

### 5.3 Error codes [P]

Existing and reusable: NOT_IN_SESSION, NO_DISPLAY, VERSION_TOO_OLD (detail 0.1.50), UNAVAILABLE.
New rows for src/protocol/errors.md (table from :21, "只加不改" :17), same text in `codeText` (src/app/ipc/ipcclient.cpp:39-88), `{}` becomes `%1`:
- `SCALE_UNSUPPORTED`: that display does not offer this step (list was old, custom scaling is on)
- `SCALE_FAILED`: the system refused
Unknown codes show the INTERNAL text (ipcclient.cpp:90), so an old UI would still show something.
Section 「串流窗口」 (errors.md:116-126) gets the texts of the panel: "显示缩放", "{}%（推荐）", "缩放已改成 {}".

## 6. Question 2: every file, hop by hop [P]

Docs first (glossary before code is a project rule).

| # | file | change |
|---|---|---|
| 1 | docs/system/glossary.md | new row 「显示缩放」 / `display_scale`, "不要叫成": 分辨率、DPI. Row :59 lists 「缩放」 as a forbidden name for window/full screen: keep, but point to the new word |
| 2 | specs/001-一体化远控/spec.md | requirement row next to :166, tests next to :365, trace row next to :393, decisions under 「待复核」 (:441 ff) |
| 3 | specs/001-一体化远控/design.md | toolbar rows :134-135, K-04 supplement :353 ff, interface list :349-351 |
| 4 | src/protocol/errors.md | codes and texts above |
| 5 | docs/system/design-system/styleguide.html | the new list control (ui-design.md:24); it has no drop-down entry today either |
| 6 | src/protocol/{hostctl,peer,ipc}.proto | section 5.2 |
| 7 | src/svc/protocol/*pb/*.go (6 files) | generated, section 6.1 |
| 8 | NODE/displayscale.go (new) | `ipcServer.SetDisplayScale`, `peerServer.SetDisplayScale`, `hostServer.DisplayScaleFinished`, draft in 6.2 |
| 9 | NODE/session.go:56 | `displaysLocked` copies the three fields |
| 10 | NODE/session.go:62-70 | `ReportDisplays`: also send the list to the current session's stream |
| 11 | NODE/peer.go:462-465 | `liveRow` copies the three fields |
| 12 | NODE/direct.go:47-57 | add `/meridiandesk.peer.v1.Peer/SetDisplayScale` |
| 13 | NODE/node.go:180-187, 226-229 | `scaleWait map[string]chan string` |
| 14 | NODE/admission.go:58-66 | `Allowed.Displays = n.displaysLocked()` |
| 15 | NODE/reconnect.go:284-299 | `Allowed` -> `Grant` carries displays; new case `ControlUpdate_Displays` -> `ConnectUpdate_Displays`, and put the list into `f.o.grant` because `rejoin` (ipc.go:205-208) replays the stored grant |
| 16 | NODE/reconnect.go:43-45 `resumeControl` | send the list after `Resumed` (a change during the break would be lost) |
| 17 | src/svc/timing/timing.go | one constant for the wait; the header says: change the spec first |
| 18 | src/host/meridiandesk_host.h:27-33 | scale fields at the **end** of `display_t` (aggregate init in src/host/test/hostctl_smoke.cpp:27-30) ; `==` then notices a changed scale by itself |
| 19 | src/host/display_scale.h, _win.cpp, _mac.{cpp,mm} (new) | read(name), set(name, step) |
| 20 | src/host/meridiandesk_host.cpp:129-136 | fill the fields |
| 21 | src/host/meridiandesk_host.cpp:205-227 | branch `hasSetDisplayScale()`: new `std::thread` as at :108-114, never on the Qt thread; then `DisplayScaleFinished` (model: `pairing_finished` :430-442) |
| 22 | src/host/meridiandesk_host.cpp:118-120 | while streaming: keep the last list, refresh only the scale, report when changed (then a change made at the desk also reaches the controller) |
| 23 | src/host/meridiandesk_host.cmake:13, 22-28 | add the new sources; there is no WIN32 branch yet |
| 24 | src/app/devices/devicesmodel.cpp:228-235 | `displayList` adds scale, recommended, steps |
| 25 | src/app/session/sessionmodel.{h,cpp} | `setDisplayScale(index, value)` modelled on :577-602 plus a busy flag; `onGrant` :323-330 takes displays, os, version **before** `applyNativeQuality()`; `onUpdate` :263-321 new branch |
| 26 | src/app/ipc/ipcclient.cpp:39-88 | new code texts |
| 27 | src/ui/session/ScalePicker.qml (new) | section 8 |
| 28 | src/ui/session/DisplayMenu.qml, ToolbarPanels.qml:83-91, SessionLayer.qml:73 | show it, pass the signal on |
| 29 | src/ui/session/StreamToolbar.qml:125 + signal + handler | condition also true when the current display has two or more steps |
| 30 | src/ui/session/ToolbarNotice.qml (new) | take :161-180 out of StreamToolbar.qml to stay at or below 200 lines |
| 31 | src/ui/meridiandesk.qrc:68-84 | register the new files |
| 32 | tests/acceptance/test_display_scale.py (new), driver.py, live.py | section 6.4 |
| 33 | NODE/displayscale_test.go (new), src/host/test/* | section 6.4 |
| 34 | tools/dev/fake_pair.py:190-212 | report scale fields, answer the command with `DisplayScaleFinished` |
| 35 | VERSION 0.1.50, PROJECT_SNAPSHOT.md, evidence.md, release notes, .devflow/state.json, docs/site/index.html | closing work |

About 30 hand-written code and test files, 6 generated, about 11 documents. For scale: R-027 (a peer method plus UI) was 24 files, +831 lines;
the display report itself (K-04) 10 files, +577.

Not needed: data dictionary (nothing stored, unless the scale is restored later, section 7), admission/*, src/svc/cmd/testproxy (generic JSON to gRPC proxy, main.go:164-190),
tests/acceptance/fakenet.py (no display code), any Sunshine patch for the call itself.

Why no Sunshine patch [I]: `display_t.name` already is the system's name of the display (`\\.\DISPLAYn` on Windows, decimal CGDirectDisplayID on a Mac), so src/host can
look it up itself. If a Mac change needs a capture rebuild, `cb.switch_display(same position)` raises it with today's callback.

### 6.1 Generated code [V]

- Go: in src/protocol run `buf format -w`, then `buf generate` (buf.gen.yaml; protoc-gen-go v1.36.12, protoc-gen-go-grpc v1.6.2). Six files under src/svc/protocol are committed.
- C++ host: `qt_add_protobuf` / `qt_add_grpc` at CMake configure (src/host/meridiandesk_host.cmake:16-17). Not committed.
- C++ app: protoc with qtprotobufgen and qtgrpcgen when qmake runs (src/ui/meridiandesk.pri:14-29). Not committed. qmake has to run again after a proto change.
- `python tools/proto.py` checks lint, format, generated code up to date, and `buf breaking` against the newest `v*` tag. Additions pass.
- docs/standards/api.md:16 says "only added fields: minor version +1". The code never did that: `ProtocolMinor = 0` (NODE/node.go:48-49), unchanged since K-01/K-02 although
  Rename, PushFileChunk, OfferFiles and RequestFile came later. Either follow the chart or note the deviation.

### 6.2 Draft of the service part (not compiled)

```go
// controller side, called by the UI
func (s *ipcServer) SetDisplayScale(ctx context.Context, r *ipcpb.SetDisplayScaleRequest) (*ipcpb.Result, error) {
	n := s.n
	n.mu.Lock()
	o, ok := n.outgoing[r.RequestId]
	if !ok || !o.granted || o.quit { n.mu.Unlock(); return &ipcpb.Result{Code: "NOT_IN_SESSION"}, nil }
	addr := o.addr
	n.mu.Unlock()
	conn, err := n.dialPeer(addr)
	if err != nil { return &ipcpb.Result{Code: "UNAVAILABLE"}, nil }
	defer conn.Close()
	ctx, cancel := context.WithTimeout(ctx, timing.DisplayScaleReply+5*time.Second)
	defer cancel()
	ack, err := peerpb.NewPeerClient(conn).SetDisplayScale(ctx, &peerpb.SetDisplayScaleRequest{RequestId: randomID(), ...})
	switch {
	case status.Code(err) == codes.Unimplemented: return &ipcpb.Result{Code: "VERSION_TOO_OLD", Detail: scaleSince}, nil
	case err != nil:                              return &ipcpb.Result{Code: "UNAVAILABLE"}, nil
	}
	return &ipcpb.Result{Code: ack.Code}, nil
}

// host side, called by the other computer
func (s *peerServer) SetDisplayScale(ctx context.Context, r *peerpb.SetDisplayScaleRequest) (*peerpb.Ack, error) {
	addr, _, err := s.caller(ctx)
	if err != nil { return nil, err }
	n := s.n
	n.mu.Lock()
	cur, ok := n.adm.Session()                       // InSession or Grace, no new admission event
	switch {
	case !ok || string(cur.Addr) != addr || string(cur.ID) != r.SessionRequestId: code = "NOT_IN_SESSION"
	case display unknown:                            code = "NO_DISPLAY"
	case step not in the reported list:              code = "SCALE_UNSUPPORTED"
	case len(n.cmdSubs.m) == 0:                      code = "UNAVAILABLE"      // no host process: say so at once
	}
	// register n.scaleWait[r.RequestId], n.cmdSubs.send(...), unlock, wait as in SubmitPairingPin
}

// answer of the host process
func (s *hostServer) DisplayScaleFinished(_ context.Context, r *hostctlpb.DisplayScaleResult) (*hostctlpb.Empty, error) {
	// under mu: replace n.displays[i], wake the waiter without blocking,
	// n.sendControl(cur.ID, ControlUpdate_Displays{n.displaysLocked()}, false), n.statSubs.send(n.statusLocked())
}
```

Use `n.adm.Session()` and not `sameCaller`: the first still works while the RequestControl stream is being re-opened.
If the code must know "direct or not", use `cur.From.Direct` / `directSessionLocked()` (direct.go:372-375): `resumeControl` creates the control without the flag (reconnect.go:45).

### 6.3 Versions [I, from verified code]

| controller | host | result |
|---|---|---|
| new | old (up to 0.1.49) | no steps reported, control hidden; a call anyway gives Unimplemented -> "版本过旧，需升级到 ≥ 0.1.50", also in direct sessions |
| old | new | unknown fields are skipped; unknown ControlUpdate case falls into `default: return false, nil` (reconnect.go:297-298) |
| new service, old host process (update half done) | | unknown command ignored silently (meridiandesk_host.cpp:205-227), waiter times out -> UNAVAILABLE |
| old service, new host process | | extra Display fields dropped, no command ever arrives |
| new UI, old service | | gRPC error -> UNAVAILABLE text (sessionmodel.cpp:586-589 pattern) |
| iPhone with the official Moonlight | new | no path, no control |

### 6.4 Tests [P]

New tests must be red first. `tests_locked` is true: editing existing files under tests/acceptance (also driver.py, live.py) and existing *_test.go makes the hook ask the user; new files are free [V].

Acceptance, new file tests/acceptance/test_display_scale.py (no try/except, no skip: run.py forbids them):
1. list carries current, recommended and steps, also with a single display
2. another step: host process gets display and step, controller shows the new current one
3. host refuses: SCALE_FAILED, nothing changes in the list
4. after the session: NOT_IN_SESSION
5. direct session: list is there, change works
driver.py: `Session.display_scale()`, `set_display_scale()` next to :132-154. live.py: scale fields in `display_list` :381-385, a branch in `_on_command` :507-533 (submit_pin :508-516 is the model).

Go, NODE/displayscale_test.go: foreign caller, wrong or ended session id, unknown display, unknown step, same request id twice, failure code from the host, timeout with the fake clock,
no host process subscribed, old host (`legacyOnly` stub, peername_test.go:41-45) -> VERSION_TOO_OLD, method open on the direct entry. `TestDirectEntryOnlyOpensControlMethods`
(direct_test.go:87-112) lists denied methods only and does not break.
Host smoke: src/host/test/{hostctl_smoke.cpp,smoke.py} (Windows/MSYS2 only).
UI without a host: environment MERIDIANDESK_IPC + MERIDIANDESK_FAKE_STREAM with tools/dev/fake_pair.py (sessionmodel.cpp:140-143, SessionLayer.qml:98-104).
Real machine evidence is required anyway (testing.md:37).

## 7. Restore the old scale at session end? (open product decision)

Settings keeps a changed scale for good. If it shall be put back, these are the hooks [V], no admission change needed:
- End of a session: `case admission.HideBanner` NODE/admission.go:93-97. It comes after the host reported `Kicked` (machine.go:429-438), so the picture is already gone. It also fires when a
  request failed before it became a session (machine.go:423-427), so the restore must do nothing when nothing was changed.
- Changing quality or a short network break is Grace, not an end: no restore in between.
- After a crash: in `Commands` (NODE/hostctl.go:56-63) when the host process subscribes and no session is active.
- Must be on disk before the change: `config.WriteFileAtomic` (src/svc/config/store.go:89). A JSON field under src/svc/config must be snake_case and registered in
  docs/system/data-dictionary.md (tools/check/data_dict.py), so this variant does touch the data dictionary.

## 8. Question 3: the toolbar [V unless marked]

### 8.1 How panels work

- One panel at a time: `panel` = "", "quality", "display", "files" (StreamToolbar.qml:64). Buttons toggle it (:127-131).
- The toolbar is its own small always-on-top window (:76-78). Its size is its content: width = max(bar, 360) :79, height = content + 8 :80.
- Opening a panel activates the window (:85); losing activation closes it (:86, not for files); leaving with the mouse closes it after 1.5 s if it never got activation (:191-195).
- Mouse on the toolbar also decides who gets Alt+Tab (R-043, `pointerOver` :62 -> SessionLayer.qml:77).
- ToolbarPanels.qml: width 360 (:41), margins 16, so 328 px inside; height from the current panel (:43-44); Esc closes (:49).
- DisplayMenu.qml (31 lines): one 34 px button per display, current = "primary" (:26).
- QualityPanel.qml (123 lines): title "画质（只影响这次连接）" (:34), OdSelect for size and frame rate, OdSlider 5-150, applies only with "按新画质重新连接" (:89-97).

### 8.2 Limits

- 200 lines per QML file, `len(lines) > MAX_LINES` fails (tools/check/qml_imports.py:20, 44-45). StreamToolbar.qml has exactly 200, StreamLoading.qml 200, FileShelfPanel.qml 177,
  QualityDefaults.qml 142, StreamBar.qml 136, QualityPanel.qml 123, SessionLayer.qml 105, ToolbarPanels.qml 101.
- Tokens only (tools/check/tokens.py): space1..4 = 4, 8, 12, 16; sizeControlHeight 28; sizeButtonHeight 34; sizeInspector 360; fontBody 13, fontFootnote 12, fontCaption 11.5.
- One primary button per screen (ui-design.md:25). The display panel already uses it for the current display.

### 8.3 Base components

| component | fits? |
|---|---|
| OdSelect (130 lines, `onGlass`) | closest to the screenshot, but see 8.4 |
| OdSlider (44) | no: steps are uneven and every tick would act |
| OdSegmented (68) | no glass colours, 9 parts in 328 px = 36 px each, too narrow for "150%（推荐）" |
| OdButton (82, `hud`, `small`) | yes, for a list or a row of steps |
Others: OdCallout, OdCheckbox, OdGroupCard, OdIcon, OdSearchField, OdSectionTitle, OdStatus, OdSwitch, OdTable, OdTextField.

### 8.4 Why not OdSelect as it is

- Its list is a Qt `Popup` without `popupType` or `margins` (OdSelect.qml:70-81). Qt's documentation: a `Popup.Item` lives in the scene of its window, `margins` is -1 by default and then
  nothing pushes it inside; only `Popup.Window` can be placed outside (doc.qt.io, Popup QML type, 6.11).
- Height of 9 steps: 9 x (17 + 16) + 10 = about 307 px. The display panel with one display is 34 + 32 = 66 px high, the quality panel about 215-230 px [I, computed from the tokens].
  The list would be cut off at the lower edge of the toolbar window. The existing lists (at most 4 and 3 entries, about 142 and 109 px) just fit into the quality panel.
- Up/Down keys emit `activated` at once (:37-38). For quality that is harmless (nothing happens until "按新画质重新连接"); for scale every key press would change the remote computer.
- `popupType: Popup.Window` would be a second window: the toolbar may lose activation (:86 closes the panel) and hover (R-043 key routing) [I, not tested].

### 8.5 Best place [P]

In `DisplayMenu.qml`, below the display buttons, for the display that is being streamed:

```
显示器 1（主）　3840×2160          <- as today
显示缩放
[100%] [125%] [✓ 150%（推荐）] [175%]
[200%] [225%] [250%] [300%] [350%]
```

- Small HUD buttons in a `Flow`: "100%" about 54 px, "150%（推荐）" about 105 px, 9 steps = 2 rows = 64 px [I, estimate]. Everything visible, one click, nothing to clip.
  An expanding inline list (9 x 28-34 px) works as well and looks more like the screenshot, because the toolbar window grows with its content.
- Not in the quality panel: its title says "only this connection", a scale stays on the remote computer, and there nothing acts before the blue button.
- No new button on the bar. The display button must then also appear with one display (StreamToolbar.qml:125), which is the usual case.
- Mark the current step with a check mark and `Accessible.checked`, not with a second primary button.
- While it runs: buttons disabled (busy). Result as a notice under the bar (`showNotice` :50-53).
- Rebuilding the list replaces the buttons (JS array model), so keyboard focus is lost after a change [I].
- Component skeleton: `ScalePicker.qml`, Column with title Text and Flow + Repeater of `OdButton { kind: "hud"; small: true }`; properties `steps`, `current`, `busy`, signal `picked`, each with a `///` comment.

## 9. Question 4: checklist

Before code
- [ ] Glossary first, then code and UI words (AGENTS.md)
- [ ] Requirement + tests in spec.md; decisions made without the user go to 「待复核」 (automation mode is on)
- [ ] Contract first: src/protocol, comments on everything, add only (api.md:27-29)
- [ ] New acceptance tests, red first; editing existing test files makes the hook ask the user
- [ ] Number: R-044 or R-046, not R-045

Code rules, all run by `python tools/test.py` (steps :30-41)
- [ ] tools/check/comments.py: purpose comment in the first 5 lines of every file, `///` in C++ headers, comment on every QML property and signal
- [ ] tools/check/qml_imports.py: 200 lines, base/ = Od prefix and no view model, no imports between modules, no continuation line after a finished property
- [ ] tools/check/tokens.py, contrast.py: only Theme values, 4.5:1
- [ ] tools/check/error_texts.py: errors.md text equals `codeText`
- [ ] tools/check/data_dict.py: only if something is stored
- [ ] tools/check/deferrals.py: "随 K-xx" needs a task row
- [ ] tools/check/log_secrets.py, listen_addr.py
- [ ] tools/check/upstream_patches.py: only if a fork changes. Commit title `meridiandesk: ...`, comment `// meridiandesk:` at the place, row in upstream/PATCHES.md, more than 300 lines alarms.
      Next numbers: sunshine 0015, moonlight-qt 0023, tailscale 0005
- [ ] tools/proto.py: lint, format, generated code fresh, breaking
- [ ] tools/gen_theme.py --check, gofmt, go vet (also with -tags fakenet), no_fakenet.py, go test, tests/acceptance/run.py
- [ ] State-changing requests carry a request id and run once (api.md:32)
- [ ] Constants with their source (comments.md:28); timing.go: change the spec first
- [ ] Skill admission-model-check only if src/svc/admission, banner/kick messages, the stream authorization patch or the state chart change

Commit and release
- [ ] `类型(模块): 做了什么`, at most 100 characters, blank line after the title (tools/check/commit_msg.py); upstream commits separate, type `upstream`
- [ ] A `fix` commit needs a test file or bugfix.md / postmortem.md (devflow hook)
- [ ] Real-machine evidence in evidence.md; side-by-side screenshots against the prototype for changed screens (ui-design.md:35)
- [ ] styleguide.html before a new component (ui-design.md:24)
- [ ] VERSION 0.1.50 for each package given to the user; PROJECT_SNAPSHOT.md; .devflow/state.json; docs/site/index.html regenerated
- [ ] Release only after the user confirms

## 10. Question 5: preferences [V]

Nothing is remembered per remote computer. What exists:

| what | where | scope |
|---|---|---|
| "follow the screen of that computer" | QSettings `meridiandesk/matchDisplay`, sessionmodel.cpp:170-178 | this user, all computers |
| default size, fps, bitrate | moonlight StreamingPreferences, saved by `setDefaultQuality` :155-167 | same |
| quality chosen in the toolbar | memory only, put back in `endStreaming` :633-650 | one connection |
| toolbar position | `streamToolbar/offsetX`, StreamToolbar.qml:59 | same user |
| others | `devices/settledAdapter`, `host/dropSendPad`, `host/privacyCover`, `share/*`, `shell/sidebarCollapsed` | same user |
| service settings | src/svc/config/store.go | this computer |
| peers.json | cache of names and versions, not preferences | this computer |

data-dictionary.md:124 describes a `ui.json` that was never built (design.md K-04 supplement no. 2).
A per-computer memory ("this PC: 60 fps, 40 Mbps") would be a new QSettings group keyed by the device id (install id), e.g. `meridiandesk/devices/<id>/...`, read in
`connectTo` (:200-205) [P]. Direct sessions have no device id; the certificate fingerprint in the connection code could serve.

## 11. Part B: adaptive bitrate

### 11.1 What exists [V]

- The quality panel restarts the stream: `changeQuality` sessionmodel.cpp:604-616 interrupts and relaunches.
- `applyNativeQuality` :180-194 takes `max(saved bitrate, getDefaultBitrate(w, h, fps))`. Not used although available at connect: `linkKind`, `latencyMs`, `latencySamples`
  (devicesmodel.cpp:259-268), size of the client screen. It was made after the user's complaint "画质不清" (spec.md:527-530): lowering it is a trade-off to show the user.
- The service pings every online computer every 5 s and keeps 12 values (NODE/latency.go:15-68). That is latency only, no throughput. The user can see it before connecting.
- `m_latencyMs` in the bar is the value from before the session, never updated (sessionmodel.cpp:234).
- No stream statistics in src/app. They live in moonlight `VIDEO_STATS` (upstream/moonlight-qt/app/streaming/video/decoder.h:11-34).
- The client already sends a per-frame loss report (0x5502, moonlight-common-c ControlStream.c:1388-1444) and our host drops it in the "type [Unknown]" branch (upstream/sunshine/src/stream.cpp:742-748).
- design.md:35 says: "不改 Sunshine、moonlight-qt 的编解码和传输". Patches 0008-0013 already touched capture and encoder; a bitrate controller needs that line changed, with the user's yes.

### 11.2 Ways to carry it [P]

| | how | contract change | good for | not good for |
|---|---|---|---|---|
| B0 | choose better start values in `applyNativeQuality` | none | Mac client with a small screen, relay links | changes during the session |
| B1 | switch in the launch request: `&meridiandesk_abr=1` at moonlight nvhttp.cpp:239-242, read at sunshine nvhttp.cpp:1403; loop runs on the host using 0x5502 | none | fast loop, no round trip through the services | needs a live encoder change on the host |
| B2 | `ipc.SetBitrate` -> `peer.SetBitrate` -> `HostCommand 5` | 3 protos, like feature A | "slider without reconnect" | a fast loop: a new connection per call, about 2-3 round trips [I] |
| B3 | existing `changeQuality` when it gets bad | none | nothing to build on the host | visible interruption |

Setting for B1: QSettings key next to matchDisplay (:170-178), a row with OdSwitch in QualityDefaults.qml and in QualityPanel.qml, a non-saved field in streamingpreferences.h next to :177-188.
`quality.bitrateKbps` stays what the user chose and becomes the upper limit.
Status ("网络慢，已降到 40 兆"): the client can compute the received rate itself; a new signal on moonlight `Session` -> SessionModel -> StreamBar.qml (136 lines, room). No message from the host needed.
If the host's reason shall be shown: `ControlUpdate` 7 / `ConnectUpdate` 14, plus a hostctl rpc.
For B2 reuse the open connection of the session (`peerLink.conn`, NODE/reconnect.go:125-128) instead of `dialPeer`.

## 12. Smoothness: what our own windows do during a stream

### 12.1 Controller: hidden endless animation in the collapsed toolbar

[V] StreamToolbar is visible for the whole session (SessionLayer.qml:61). Collapsed it only sets `opacity: 0` on the bar (StreamToolbar.qml:115). The status chip in it
(StreamBar.qml:78-85) has kind "direct" on a direct link, and OdStatus runs an endless ripple while the item is *visible* (OdStatus.qml:47-57). Opacity 0 does not count as invisible.

[I] So Qt renders that small transparent, always-on-top window at the refresh rate for 70 % of every 2.4 s, all session long, and wakes the main thread, which is also the thread that
handles SDL input during a stream (session.cpp:1992 "Hijack this thread to be the SDL main thread"). Same class of behaviour is described for hidden items on the Qt mailing list (interest, July 2013)
and in a KDE change for a spinner at opacity 0. The cost here was not measured; expect little CPU, but it is a second window that is composed over the video.

Fixes [P], choose one:
- StreamBar.qml:82: use kind "ok" for a direct link. Same green on glass (OdStatus.qml:19), no ripple. Smallest and safest.
- StreamToolbar.qml:115: `opacity: root.reveal; visible: opacity > 0` on one line (the file has no free line). Check that the first frame after expanding has the right window height,
  because `height` (:80) depends on the Column.
Either keeps rule ui-design.md:29 (only status dot and connection path may loop).

### 12.2 Host: privacy cover

[V] src/ui/host/PrivacyCover.qml puts one full-screen topmost window on every screen during a session, on by default (AgentRoot.qml:47), with a new line of code every 350 ms per column
(CodeRain.qml:70-80) and an endless opacity animation (PrivacyCover.qml:67-72). Excluded from capture on Windows (captureguard.cpp:19). The collected logs show it was on in this PC's sessions.

[V, probe] CPU of the background process on this PC: 1203 s in total since 2026-12-20 15:49; idle rate 0.0039 s/s over 60 s; 7 controlled sessions with 14 922 s.
That leaves about 570 s for the sessions = **3.8 % of one core**. So it is not a CPU problem on this PC. GPU time, the compositor's share, and weaker hosts were not measured.
A cheap experiment for a stutter complaint: one session with 「防窥模式」 off.

### 12.3 Not a problem [V]

The main window is hidden while streaming (StreamSegue.qml:52), so its animations do not render. Device list pushes come every 5 s. ControlBanner is 1x1 px and does not animate (ControlBanner.qml:24-43).
FileDropPad animates only on events.

## 13. Fits with the notes of the other agents

scale-win.md in this folder (not checked by me): a host process call is possible on Windows without a Sunshine patch; one capture rebuild of 0.34-0.52 s per change; the next connection takes 2-5.6 s longer;
steps for a 4K screen 100-350 % (9 steps, matches the size used in 8.4); restore at session end recommended; HideBanner named as hook, same as section 7.
Difference: it uses the changed-list report as the answer; I propose a separate `DisplayScaleFinished`, because a refusal has no other way back.
client.md: even display pacing is missing on both clients; restarting a stream takes 1-7 s, so B3 is a poor choice.

## 14. Probe output

```
git: HEAD daf3335, VERSION 0.1.49, 13 modified files
process times: background process CPU 1202.7 s -> 1203.0 s, uptime 176 892 s, idle rate 0.0039 s/s
control-plane-agentcpu.py: sessions 7, total_s 14922, longest 11871 1951 757 165 87 53 38; none open
display: 3840x2160 at 60 Hz; no session was running during the two CPU probes (last one ended 16:55:11)
```

## 15. Not known

- Whether R-044 is reserved.
- Whether the scale should be put back at session end, and whether guests and direct controllers may change it (they already have mouse and keyboard, so it gives them nothing new).
- Whether a Mac change alters the pixel size, and so whether the capture must be rebuilt (other agent).
- Real clipping of a 9-entry popup and the behaviour of `Popup.Window` in the toolbar window: not run.
- Real cost of the hidden toolbar animation and of the cover on GPU and compositor: not measured.
- The missing pointer and wrong key swap in direct sessions to a Mac: derived from code, never seen running; no report found in the docs.
- With changing IPv6 privacy addresses a second connection of a direct session could come from another address and get NOT_IN_SESSION: not tested. Reusing `peerLink.conn` would avoid it.
- Whether the encoder can change its bitrate without a rebuild: not checked here.
