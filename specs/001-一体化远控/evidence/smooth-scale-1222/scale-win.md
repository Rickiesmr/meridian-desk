# Changing the display scale of a Windows host from the app

Test PC for every probe: Windows 11 Pro, build 26300.10248 (26H2), one 3840x2160 screen, 150 % = recommended.
Nothing was ever set: no DisplayConfigSetDeviceInfo, no SPI_SET*, no registry write. Repo untouched.
Line numbers refer to the working tree of 22 Dec, which holds somebody else's uncommitted edits in `src/protocol/ipc.proto` and `src/svc/node/{admission,direct,ipc,node,reconnect}.go`. Look for the function name if a line is off, and check the "next free" proto numbers again before using them.

How to read the marks

- [V-probe] seen in a read-only probe on this PC or in the copied logs
- [V-read] read in source code or in the disassembly of the system files of build 26300 (static, never executed)
- [Doc] public page, URL in section 9
- [Inf] inference, not confirmed

---

## 0. Short answer

1. Settings uses `DisplayConfigGetDeviceInfo` type -3 (read) and `DisplayConfigSetDeviceInfo` type -4 (write). Struct sizes 32 and 24 bytes. It acts at once, per display, persists, no sign-out.
2. This PC: min -2, cur 0, max +6 -> recommended 150 %, current 150 %, choices 100 125 150 175 200 225 250 300 350.
3. The call can be made by our host process (SYSTEM, console session). The kernel checks integrity and session, not the user, and writes the value into the hive of the user of that *session*. Read, not run.
4. During a stream: resolution, mouse mapping and encoder size do not change. The capture is still rebuilt once, because `IDXGIFactory1::IsCurrent()` turns FALSE: 0.34-0.52 s without frames (measured on other display changes).
5. Hidden cost: the same counter makes the *next* connection probe all encoders again: 3.0-6.6 s instead of 0.8-1.0 s from request to first encoder (measured).
6. Restore at session end is what most products do for what they change (resolution). Recommended: restore by default, keep on request.
7. Everything can live in our own code (`src/host`, `src/svc`, `src/app`, `src/ui`). No Sunshine patch is needed for the feature itself. One small Sunshine patch would remove the cost in points 4 and 5.

---

## 1. Mechanisms

### 1.1 Types -3 and -4 (what Settings uses)

Not in the SDK: `wingdi.h:3034-3053` (10.0.26100.0) documents types 1..17 only. Header struct `wingdi.h:3062-3068`.

```c
// natural 4-byte alignment, no #pragma pack
struct DPI_SCALE_GET {                       // type -3 (0xFFFFFFFD), size 32 (0x20)
  DISPLAYCONFIG_DEVICE_INFO_HEADER header;   // off 0  INT32 type; UINT32 size; LUID adapterId; UINT32 id   = 20 bytes
  INT32 minScaleRel;                         // off 20 lowest step relative to the recommended one, <= 0
  INT32 curScaleRel;                         // off 24 current step, relative
  INT32 maxScaleRel;                         // off 28 highest step, relative, >= 0
};
struct DPI_SCALE_SET {                       // type -4 (0xFFFFFFFC), size 24 (0x18)
  DISPLAYCONFIG_DEVICE_INFO_HEADER header;
  INT32 scaleRel;                            // off 20
};
static const int STEPS[12] = {100,125,150,175,200,225,250,300,350,400,450,500};
// recommendedIndex = -minScaleRel;  percent = STEPS[recommendedIndex + rel];  rel = index(percent) - recommendedIndex
```

`adapterId` + `id` are those of the path's **source** (`sourceInfo`), not the target. With the target id the call returns 87 [V-probe].

Proof that Settings uses exactly this [V-read], `SettingsHandlers_PCDisplay.dll`:

```
0x7da78: mov DWORD PTR [rbp-0x20],0xfffffffc     ; type  = -4
0x7da7f: mov DWORD PTR [rbp-0x1c],0x18           ; size  = 24
0x7da9b: mov QWORD PTR [rbp-0x18],rax            ; adapterId
0x7daa7: mov DWORD PTR [rbp-0x10],eax            ; source id
0x7daaa: mov DWORD PTR [rbp-0xc],ebx             ; scaleRel
0x7daad: call DisplayConfigSetDeviceInfo
```

The only caller (0x5ba30) carries the name `ApplyDpiOverrideChange`; the setting is `SystemSettings_Display_Scaling_ItemSizeOverride`. The reader 0x7eae8 uses type -3, size 0x20, clamps cur into [min,max]; 0x7ee00 indexes a 12-entry table 100..500 at 0xb21f0. No use of SPI 0x9E/0x9F in that DLL.

Return codes

| code | when | source |
|---|---|---|
| 0 | done | |
| 87 ERROR_INVALID_PARAMETER | wrong size (20/24/28/36/40 tried), target id instead of source id, unknown LUID | [V-probe] |
| 122 ERROR_INSUFFICIENT_BUFFER | size < 20 | [V-read] |
| 5 ERROR_ACCESS_DENIED | caller below medium integrity, job with UILIMIT_DISPLAYSETTINGS (0x10), session not WDDM-connected | [V-read] win32kbase 0x1d76f0 |
| 31 ERROR_GEN_FAILURE | display not ready in the session | [V-read] |

The public page for the setter lists the same codes and says access is denied without access to the console session / current desktop or in a remote session [Doc 3].

Effect and persistence [V-read]

- user32 (0x65d70) only wraps `NtUserDisplayConfigSetDeviceInfo` (win32kbase 0x1d76f0) -> `DrvDisplayConfigSetScaleFactorOverride` (0x1e7980) -> dxgkrnl 0x1e9bf0.
- dxgkrnl 0x1e9940 writes `DpiValue` (REG_DWORD, the relative step) first to `HKLM\SYSTEM\CurrentControlSet\Control\GraphicsDrivers\ScaleFactors\<monitor>` and then to `<user hive of the session>\Control Panel\Desktop\PerMonitorSettings\<monitor>`. Its own error text says the HKCU write is done even if the HKLM one fails.
- Then 0x1ded94: `GreIncrementDisplaySettingsUniqueness`, broadcast `WM_SETTINGCHANGE` with wParam 0x9F, `xxxResetDisplayDevice` -> `WM_DISPLAYCHANGE`. No mode set.
- Immediate, confirmed independently: Wine's conformance test (run against real Windows) loops from min to max, sets each step and expects the primary DPI to be `STEPS[..]*96/100` right after each call [Doc 5]. Microsoft lists "logoff-free DPI change" since Windows 8.1 [Doc 6].

### 1.2 SystemParametersInfo SPI_SETLOGICALDPIOVERRIDE (0x009F)

`winuser.h:12635-12639`: GET 0x009E, SET 0x009F, "minimum" -2, "maximum" 2.

- SET [V-read, win32kfull 0x1a5360]: `uiParam` = relative step (-11..+11), does nothing without SPIF_UPDATEINIFILE, applies **the same relative step to every display**. No monitor choice. Goes through the same driver call, so it also acts at once.
- GET [V-probe]: returns only 4 bytes. `uiParam` 0/1/2/0x9F gave -2 (= min), `uiParam` 0x9E gave 0 (= cur). Not usable as a reader.
- README of a public sample: only the primary/one monitor, cannot read the current value, a too high value gives the maximum [Doc 1].
- Verdict: do not use. Wrong for two monitors, cannot be verified.

### 1.3 Registry `HKCU\Control Panel\Desktop\PerMonitorSettings\<monitor>\DpiValue`

This is the store behind -4, not an interface. Read again at logon and on a display reset [V-read reader 0x417990; when it is re-read is Inf]. Writing it alone does nothing now; guides that edit the registry tell the user to sign out [Doc 14]. Here: one key, DpiValue = 0 [V-probe].

### 1.4 Custom scaling (LogPixels + Win8DpiScaling)

`HKCU\Control Panel\Desktop\LogPixels` + `Win8DpiScaling=1`: one value for all monitors, needs sign-out both ways [Doc 13, 14]. Here: Win8DpiScaling = 0, no LogPixels [V-probe].

| route | per display | acts at once | persists | sign-out |
|---|---|---|---|---|
| -4 | yes | yes | yes (HKLM + session user) | no |
| SPI 0x9F | no, all | yes | yes | no |
| PerMonitorSettings | yes | no | yes | yes |
| custom scaling | no, all | no | yes | yes, to set and to clear |

Even with -4, programs that are only system-DPI-aware keep the DPI of their start and get stretched (blurry) until restarted (Windows 10 1803+) or until sign-out (older / feature off) [Doc 7, 8].

### 1.5 Where the recommended value comes from [V-read dxgkrnl 0x5afd0, 0x5f448, 0x5b0a8; win32kfull 0x22c870, 0x37b038]

1. `v = rawDPI * d * 100 / 26880`, d = 280 for this external screen (28 inch viewing distance, name inferred).
2. thresholds: <120 -> 100, 120-138 -> 125, 139-177 -> 150, 178-231 -> 200, 232-274 -> 250, 275-324 -> 300, 325-374 -> 350, 375-449 -> 450, >=450 -> 500. 175, 225 and 400 are never recommended.
3. lowered until the desktop still has at least 800x600 logical pixels.
4. No physical size in the EDID: the largest step that leaves at least 720 lines (4K -> 300 %, 1440p -> 200 %, 1080p -> 150 %).

Check: raw DPI here 137 [V-probe] -> 142.7 -> 150 %, matches Settings. By the same rule 27" 4K (163) -> 150 %, 24" 4K (184) -> 200 %, 27" 1440p (109) -> 100 %, all well known defaults [Inf].
Microsoft says only that physical size and native resolution are used, that projectors may report size 0 [Doc 9], and that viewing distance is part of the default since 8.1 [Doc 6].

### 1.6 What limits the maximum [V-read dxgkrnl 0x5f448]

Largest step f with `long*100/f >= 800` and `short*100/f >= 600`.

| mode | highest step |
|---|---|
| 5120x2880 | 450 |
| 3840x2160 | 350 (probe: max +6 = 350, matches) |
| 2560x1600 | 250 |
| 2560x1440 | 225 |
| 2868x1320 | 200 |
| 1920x1080 | 175 |
| 1366x768, 1280x800 | 125 |
| 1280x720 | 100, nothing to choose |

An out-of-range step is **not rejected**: it is clamped when applied but the raw number is stored (range -11..+11 only logged). Validate before calling [V-read].

---

## 2. Probe on this PC

`python -I scale-win-probe.py pmv2` (GET calls only), output:

```
sizeof header=20 DPI_GET=32 (offsets min=20 cur=24 max=28); a DPI_SET would be header + one int32 = 24
GetDisplayConfigBufferSizes -> 0 paths 1 modes 2
QueryDisplayConfig -> 0
path 0: source id=0 target id=8451 gdi='\\.\DISPLAY1' mode=3840x2160 at (0,0)
  type -3 size 32 -> r=0 min=-2 cur=0 max=6
  recommended=150% current=150% available=[100, 125, 150, 175, 200, 225, 250, 300, 350]
  size 20: r=87   size 24: r=87   size 28: r=87   size 36: r=87   size 40: r=87   (nothing written)
  size 32: r=0 bytes changed after the header: (20, 31)
  addressed with the target id -> r=87
HMONITOR '\\.\DISPLAY1': rcMonitor 3840x2160; GetDpiForMonitor effective=144, angular=136, raw=137
  GetDpiForSystem=144; libdisplaydevice formula = 150%
SPI_GETLOGICALDPIOVERRIDE uiParam=0 -> [-2]   uiParam=0x9E -> [0]
```

Why this proves the layout: only size 32 is accepted, exactly bytes 20..31 are written (buffer pre-filled with 0xAA), and the three numbers give 150 % recommended / 150 % current, as Settings shows, with 350 % as the computed limit for 3840x2160.

The probe did not disturb the running stream: the live host log has no line between 16:22:45 and the normal session end at 16:55:11, although the probe ran at 16:37, 16:44, 16:45 and 16:54 in between, in all four awareness modes.

Independent products/samples with the same structs: lihas sample, imniko/SetDPI, Wine tests [Doc 1, 2, 5]. NirSoft MultiMonitorTool offers `/SetScale` with an absolute or relative value for Windows 10 and 11 [Doc 4].

---

## 3. Process context

### 3.1 Which process

`src/svc/cmd/meridiandesk-svc/host_windows.go:86-128`: the host gets a copy of the service's own SYSTEM token with `TokenSessionId` = console session, desktop `winsta0\default`.

What the kernel looks at for -4 [V-read win32kbase 0x1d76f0]

- integrity of the caller >= medium (SYSTEM passes), no UI-limited job (we use none: grep for JobObject/UILIMIT in src/svc, src/app, src/host finds nothing)
- the session must be the WDDM-connected one (console)
- **no check of the user, of the input desktop or of the lock screen**

Where the value goes: the path of the user hive is kept per session in dxgkrnl (0x423fc8, `RtlFormatCurrentUserKeyPath`, refreshed at logon through `NtUserUpdatePerUserSystemParameters`). The routine that writes (0x1e9940) takes that stored path, not the caller's token. So a SYSTEM caller in the console session writes to the logged-in user's `PerMonitorSettings`.

Consequences

- Host process (SYSTEM): should work, also while the screen is locked and when the agent is not running. [V-read + Inf, must be run once]
- Agent (`meridiandesk.exe --agent`, normal user): works too, but only while a user is logged on and the agent is alive.
- Service (`meridiandesk-svc.exe`, session 0): no. It is not in the console session.
- Nobody logged on yet: the stored path is then that of the default profile, the value would not follow the user [Inf]. HKLM is written as well.

Existing precedent: libdisplaydevice already calls `DisplayConfigSetDeviceInfo` (HDR on/off) from this kind of process, `third-party/libdisplaydevice/src/windows/win_api_layer.cpp:661-733`.

Type -3 from SYSTEM is not proven by a run. The logs only prove that `QueryDisplayConfig` and `GET_SOURCE_NAME` work there (display names and resolutions are logged).

### 3.2 From `\\.\DISPLAYn` to adapterId + sourceId

`QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS)` -> for each path `DisplayConfigGetDeviceInfo(GET_SOURCE_NAME)` with `sourceInfo.adapterId/id` -> compare `viewGdiDeviceName`. Same thing upstream: `win_api_layer.cpp:490-530` (query) and `:635-648` (`getDisplayName(path)`).

- Several GPUs: each path has its own adapterId, nothing special to do.
- LUIDs change with a reboot or driver restart: look them up on every call, never store them.
- Mirrored screens: two paths, one source -> one scale for both.
- Our own host library already knows the name for each display number: `display_t.name` (`src/host/meridiandesk_host.h:27-34`), `capture_position()` (`src/host/meridiandesk_host.cpp:394-409`), list from `platf::display_names` (`upstream/sunshine/src/platform/windows/display_base.cpp:1127-1192`).

### 3.3 How libdisplaydevice gets "resolution_scale" - do not reuse it

`win_api_layer.cpp:735-778` `getDisplayScale()`:

```cpp
const auto width {static_cast<double>(*enum_data.m_width) / static_cast<double>(source_mode.width)};
return Rational {static_cast<unsigned int>(std::round((static_cast<double>(GetDpiForSystem()) / 96. / width) * 100)), 100};
```

It never uses type -3. In a per-monitor-aware process (ours) the width ratio is 1 and the result is just `GetDpiForSystem()`:

- the same number for every monitor
- **not updated by a scale change**: `GetDpiForSystem()` returns the process' own system DPI, stored when the process starts (win32kfull `InitProcessSystemDpi` 0x20f260). The other writers are session start (win32kbase 0x186f70, 0x1c35a0), a forced change of the process' DPI awareness (win32kfull 0x1fde9a) and, for some calls, `xxxUserSetDisplayConfig` (win32kbase 0x18fda8, all processes at once). None of them is in the -4 path as far as I could follow it [V-read]. Microsoft documents that each process has its own system DPI [Doc 7]

So after a scale change the host would normally keep reporting the old value. Correct live readers: type -3, or `GetDpiForMonitor(MDT_EFFECTIVE_DPI)` for the current percent only.
`EnumeratedDevice` does not expose adapterId/sourceId (`types.h:171-197`), so a setter needs its own small lookup.

---

## 4. Effect on a running stream

| question | answer | basis |
|---|---|---|
| resolution changes? | no, the path contains no mode set; host numbers are physical | V-read |
| host DPI aware? | yes, per-monitor v2, set in `display_base.cpp:524-540`; at 150 % the log shows `Capture size 3840x2160`, `Virtual Desktop 3840x2160` | V-probe (logs) |
| mouse mapping? | unchanged: `src/input.cpp:847-868` uses env_width/env_height (physical virtual screen, `display_base.cpp:551-552`), sent as 0..65535 of the virtual desktop | V-read |
| pointer size on the controller? | unchanged when the controller draws its own pointer (0.1.41+, patch 0010); with older clients and iPhone the pointer in the picture grows with the scale | Inf |
| capture restart? | **yes, one full restart** | below |
| ACCESS_LOST too? | unknown. If it comes, `reduplicate_in_place()` (`display_base.cpp:232-279`) handles it, the mode is the same | - |

Why the capture restarts

- `display_base.cpp:329-332`: every frame `if (!factory->IsCurrent()) -> capture_e::reinit`.
- dxgi.dll 0x46940 (`IsCurrent`, found through the vtable) compares a counter in GDI shared memory (+0x180090) with the value from factory creation. `GreIncrementDisplaySettingsUniqueness` bumps it, and -4 calls that. The public page speaks only of adapters coming and going [Doc 10]; Sunshine's comment already says HDR and "other display changes".
- `video.cpp:1762 ff` then tears down display and encoder and builds both again.

Measured time without frames, from "DXGI factory not current" to "created encoder" in this PC's host logs: 337, 369, 492, 517 ms (sunshine.log), 374, 411 ms (sunshine.log.3). These six were display wake-ups at session start (each group follows a Kernel-Power 566 event by 3-9 s), not scale changes.

Second cost, next connection

`display_base.cpp:1199-1225` `needs_encoder_reenumeration()` keeps a static factory and asks the same `IsCurrent()`. When it is FALSE, `video.cpp:3302` probes all encoders again before the stream starts. From the copied logs (`python -I scale-win-reprobe.py ../logs/win-host/sunshine.log ../logs/win-host/sunshine.log.?`, 16 sessions), request accepted -> stream encoder ready:

```
with re-probe    (9 sessions): 3031 3247 3613 3962 3998 4382 4802 6363 6581 ms   (probe itself 2052-5606 ms)
without re-probe (7 sessions):  756  807  845  859  872  928  992 ms
```

Any scale change, and also restoring the scale after the session, leaves the counter different, so the next connection pays this.
The start-up probe already records the adapter state (patch 0012, `video.cpp:3532-3540`), so these 9 re-probes come from display changes after the host started, not from "first session after boot".

Our own windows on the host (agent process, per-monitor v2, verified on the running process)

- All overlays bind to `Screen.*` / `screen.*`: `ControlBanner.qml:23-27`, `PrivacyCover.qml:35-38`, `FileDropPad.qml:48-52`, `NoticeStack.qml:33-34`.
- Qt 6.11.3 is shipped. Qt 6.11 source: WM_DISPLAYCHANGE -> `QWindowsScreenManager::handleScreenChanges()` -> `handleScreenLogicalDotsPerInchChange` -> `processScreenLogicalDotsPerInchChange` -> `updateHighDpiScaling()`, `updateGeometry()`, new device pixel ratio per window [Doc 11, 12]. The kernel always sends WM_DISPLAYCHANGE after -4. So the bindings are recomputed. [V-read]
- Open Qt bug: a QML window can keep a stale device pixel ratio after the scale of a 4K screen is changed while it is full screen (QTBUG-137092, unresolved, reported for 6.7/6.8) [Doc 15].
- WM_DPICHANGED can arrive before WM_DISPLAYCHANGE (QTBUG-119851). It suggests a rectangle scaled by new/old DPI. For the privacy cover, going 200 -> 150 % could shrink the window to 3/4 for a moment before the bindings make it full size again: a short gap in the cover [Inf]. Test this one, or hold the change while the cover is on.
- "Skip in capture" (`captureguard.cpp:19`, WDA_EXCLUDEFROMCAPTURE) belongs to the window handle and stays [Inf].

---

### Side findings for the smoothness question (same code paths)

- Four of the 16 sessions show, 3-9 s after the display was woken, ACCESS_LOST -> "fast recover ok" -> "DXGI factory not current" -> full restart, two of them twice about 2 s apart. On 22 Dec the fast recover itself took 817 and 733 ms (2-4 ms on 20/21 Dec), so these two sessions had about 1.3 s without new frames a few seconds after connecting.
- 9 of the 16 sessions paid the 2.1-5.6 s encoder re-probe before the first picture.
- 7.3 below removes both the second half of the restart and the re-probe when nothing about the adapter or the output changed.

---

## 5. Restore at the end? What others do

| product | behaviour | source |
|---|---|---|
| RDP | scale is part of the session: the client sends desktopScaleFactor 100-500 when connecting; a user inside a remote session cannot change the DPI (old Microsoft KB 2544872) | Doc 16, 17, 30 |
| Horizon | DPI follows the client, optional per connection; display scaling remembered per remote desktop | Doc 18 |
| Citrix VDA | resets the DPI at every connect so it follows the client; a registry switch turns that off | Doc 19 |
| Chrome Remote Desktop | stores the first original resolution of each monitor, restores it on disconnect if a flag is set | Doc 20 |
| AnyDesk | adapts the remote resolution, restores after the session; no scale option documented | Doc 21 |
| Parsec | switches the resolution back when the last client leaves, except after an unexpected exit (page read as search excerpt only) | Doc 22 |
| LogMeIn, ISL Online | resolution goes back at session end (search excerpts) | Doc 23, 24 |
| Jump Desktop (Fluid) | changes the resolution temporarily (search excerpt) | Doc 25 |
| ScreenConnect | does **not** restore; users ask for it, vendor says a poll preferred leaving it | Doc 26 |
| TeamViewer | users complain that it is not restored (title/excerpt only) | Doc 27 |
| Apollo (Sunshine fork) | its `scale_factor` multiplies the render resolution only, it is not Windows scaling | Doc 28 |

No product outside RDP/VDI was found that offers the remote Windows scale directly. Not found is not proof: ToDesk, UU, Sunlogin, Splashtop could not be confirmed either way.

Recommendation

- Restore by default after the last session ends. The value was chosen for the controller's screen; the person at the desk gets back what they had, and programs that were blurry become sharp again.
- Offer "keep this scale" for people who really want to change the host.
- Remember before the first change: monitor, original step, step we set. Store it on disk **before** calling -4, so a crash, power cut or update can still restore (the resolution tools' known weak spot).
- Restore only if the current step is still the one we set. If somebody changed it at the desk, leave it.
- The 60 s reconnect grace is not a session end (`src/svc/admission/machine.go:196`; HideBanner comes only from `end()` before a session started, `:424-428`, and from `finishClosing()`, `:435-438`, after the viewer was kicked), so a short network drop does not flip the scale and the restore never shows as a freeze.

---

## 6. Failure modes

- **Custom scaling active**: cur comes back as 1234568 or 1234569 (outside [min,max]) [V-read dxgkrnl 0x5b0a8]; Settings hides it by clamping. Show "custom scale, needs sign-out on that computer" and do not offer the list.
- **Low resolution**: 1366x768 and 1280x800 have 100/125, 1280x720 only 100. Hide the control when there is one step.
- **Resolution changes later**: the stored number is relative to the recommended step, so the percent can change with the mode. Re-read after every change.
- **Virtual displays / dummy plugs**: normal sources, same calls. Without physical size Windows recommends 300 % at 4K, 150 % at 1080p (rule 1.5 no. 4) [V-read, for virtual drivers Inf]. A driver without EDID can report the size through a callback [Doc 29]. Our "recommended" label must come from -3, never from our own table.
- **Host itself in an RDP session**: -4 returns 5 in a session that is not WDDM-connected; Settings has a separate page there without this call. Our host is tied to the console session, so it would act on the console, which nobody sees then.
- **Two identical monitors without serial number** may share one stored setting; Microsoft asks for a unique serial "to track user preferences" [Doc 9] [Inf].
- **Windows 10**: per-display change without sign-out since 8.1; a shipping tool offers it for 10 and 11 [Doc 4]. Differences: per-process system DPI only from 1803; Windows 10 may show a "fix blurry apps" notification that takes the focus after a change (Wine's test disables it) [Doc 5]. First build with -3/-4: not found. Not tested on 10.
- **Policies**: no MDM/group policy locks the scale; the display policies only cover per-process DPI and GDI scaling [Doc 8].
- **Undocumented interface**: treat every error as "not available on this computer", hide the control, log type, size, result.
- **Blocking**: -4 broadcasts messages while it runs. Call it from a fresh thread without windows, never from the hostctl Qt thread (same reason as `report_displays`, `meridiandesk_host.cpp:103-118`).

---

## 7. Proposed change (no code was written)

### 7.1 Feature, host process does the call

| layer | place | change |
|---|---|---|
| proto | `src/protocol/hostctl.proto` HostCommand oneof (next free 4), Display (next free 5) | `SetScale set_scale = 4 {display_index, percent, only_if_percent}`; Display: scale, recommended, list of steps, custom flag |
| proto | `src/protocol/peer.proto` Display (next free 6), `src/protocol/ipc.proto` Display (next free 6) | same fields; rpc `SetDisplayScale` next to `SwitchDisplay` |
| host | new `src/host/display_scale_win.cpp/.h`, `src/host/meridiandesk_host.cmake:22-28` (add a WIN32 branch) | `readScale(name)`, `setScale(name, percent)` |
| host | `meridiandesk_host.cpp:201-223` subscribe() | branch `hasSetScale()`: fresh thread, look up name through the reported list, set, re-read, report |
| host | `meridiandesk_host.cpp:103-148` report_displays() | fill the scale fields; during a session `list_displays()` returns nullopt (`upstream/sunshine/src/main.cpp:499-502`), so reuse the last list and refresh only the scale |
| host | `meridiandesk_host.h:27-34` display_t | scale fields; its `==` then reports a changed scale by itself |
| service | `src/svc/node/session.go:49-59` displaysLocked, `:72-107` SwitchDisplay as the pattern | copy fields; `ipcServer.SetDisplayScale`, `peerServer.SetDisplayScale` (same caller check, request id once) |
| service | `src/svc/node/direct.go:47-57` directMethods | add the new method, else direct connections cannot use it |
| service | old peers | `codes.Unimplemented` -> `VERSION_TOO_OLD`, as in `fileshelf.go:81-82` (`forward()` in `ipc.go:296-313` turns it into UNAVAILABLE) |
| service | `src/svc/node/admission.go:93-97` HideBanner = the session has really ended (also sent when a request is refused before it starts: then nothing is stored, nothing to do) | send the restore command; state file through `config.WriteFileAtomic` (`src/svc/config/store.go:89`); on `Commands` subscribe (`hostctl.go:56-63`) with no session, restore what a crash left |
| client | `src/app/session/sessionmodel.cpp:577-602` switchDisplay as the pattern | `setDisplayScale(int percent)`; `m_displays` is a snapshot from session start (`:226`), so update the entry after success |
| UI | `src/ui/session/DisplayMenu.qml`, `ToolbarPanels.qml:83-91` | list of steps, "(recommended)" mark, "keep after the session" |
| UI | `src/ui/session/StreamToolbar.qml:125`, `StreamBar.qml:100-106` | the display button is hidden when the host has one screen (`displays.length > 1`); the usual host has one, so the scale needs its own entry |

Draft of the host part (not compiled):

```cpp
struct scale_get_t { DISPLAYCONFIG_DEVICE_INFO_HEADER header; INT32 min_rel, cur_rel, max_rel; };
struct scale_set_t { DISPLAYCONFIG_DEVICE_INFO_HEADER header; INT32 rel; };
static_assert(sizeof(scale_get_t) == 32 && sizeof(scale_set_t) == 24);
constexpr int steps[] {100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500};

// 1. QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS), retry on ERROR_INSUFFICIENT_BUFFER; GET_SOURCE_NAME == L"\\\\.\\DISPLAYn"
// 2. scale_get_t g {{(DISPLAYCONFIG_DEVICE_INFO_TYPE) -3, sizeof(g), adapter, id}}; DisplayConfigGetDeviceInfo(&g.header)
// 3. custom = g.cur_rel < g.min_rel || g.cur_rel > g.max_rel  -> refuse
// 4. rel = index_of(steps, percent) - (-g.min_rel); refuse unless g.min_rel <= rel && rel <= g.max_rel; skip if equal
// 5. scale_set_t s {{(DISPLAYCONFIG_DEVICE_INFO_TYPE) -4, sizeof(s), adapter, id}, rel}; DisplayConfigSetDeviceInfo(&s.header)
// 6. repeat 2, report what Windows really uses now
```

Handy default for the list ("same size as on this computer") [Inf]: `percent = clientScale * hostWidthPx / shownWidthPx`, rounded to a step. Mac 2560x1600 at 2x showing a 3840-wide host full screen: 200 * 3840 / 2560 = 300 %. Windows 4K at 150 % showing 4K: 150 %.

### 7.2 Same call in the agent (fallback)

`ipc.HostEvent` oneof next free 9 (`src/protocol/ipc.proto:436-458`), handled in `src/app/agent/agentmodel.cpp:74-100` onEvent. Runs as the user, so persistence is beyond doubt. Does nothing on the lock screen, at the logon screen or when the agent is gone. Use only if the SYSTEM test in section 8 fails.

### 7.3 Remove the two costs (small Sunshine patch)

- `display_base.cpp:329-332`: when `IsCurrent()` is FALSE, create a new factory, find the same adapter LUID and output name, compare DesktopCoordinates, Rotation, virtual-screen metrics (env_width/env_height), and with `IDXGIOutput6::GetDesc1` ColorSpace and BitsPerColor. All equal -> keep capture and encoder, only replace `factory`. Anything different -> full restart as today.
- `display_base.cpp:1199-1225` needs_encoder_reenumeration: same idea, compare the adapter list (LUID, vendor, device, driver version) before asking for a new probe.
- Gain: scale change without the 0.34-0.52 s gap; 2.0-5.6 s faster start for connections that follow a display wake-up or a scale restore (9 of 16 sessions in these logs re-probed).
- Not tested. Risk: an adapter change that these comparisons miss would leave a dead capture; the existing error paths would still restart it.

---

## 8. Tests that need somebody who may change the scale

1. Host as installed (SYSTEM): set 150 -> 175 -> 150 on a spare PC. Expect result 0, picture changes, `HKCU\...\PerMonitorSettings\<monitor>\DpiValue` of the logged-in user becomes 1 then 0, `HKU\.DEFAULT` untouched.
2. Count per change in sunshine.log: "DXGI factory not current", "AcquireNextFrame [0x887A0026]", time to "created encoder".
3. Locked screen, UAC prompt open, nobody logged on after a reboot; then sign in and check the value.
4. Sign out and in again: value kept.
5. Banner, notices, file pad and privacy cover after 150 -> 200 and 200 -> 150 (gap in the cover?).
6. Two monitors with different scales, one of them on another GPU; mirrored mode.
7. Windows 10 22H2: result codes, notification that takes the focus.
8. Custom scaling on: cur = 1234568/1234569.
9. Next connection after a restore: duration with and without 7.3.

---

## 9. Sources (generic queries only; GitHub files were read through raw.githubusercontent.com)

1. https://github.com/lihas/windows-DPI-scaling-sample
2. https://github.com/imniko/SetDPI (DpiHelper.h)
3. https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-displayconfigsetdeviceinfo
4. https://www.nirsoft.net/utils/multi_monitor_tool.html (/SetScale, version 2.20)
5. https://github.com/wine-mirror/wine/blob/master/dlls/user32/tests/monitor.c (test_DisplayConfigSetDeviceInfo, read through the raw file)
6. https://learn.microsoft.com/en-us/windows-hardware/manufacture/desktop/high-dpi-and-windows?view=windows-11
7. https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getsystemdpiforprocess , https://learn.microsoft.com/en-us/windows/win32/hidpi/high-dpi-desktop-application-development-on-windows
8. https://learn.microsoft.com/en-us/windows/client-management/mdm/policy-csp-display
9. https://learn.microsoft.com/en-us/windows-hardware/design/component-guidelines/display
10. https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgifactory1-iscurrent ; ACCESS_LOST reasons: https://learn.microsoft.com/en-us/windows/win32/api/dxgi1_2/nf-dxgi1_2-idxgioutputduplication-acquirenextframe
11. https://github.com/qt/qtbase/blob/6.11/src/plugins/platforms/windows/qwindowsscreen.cpp
12. https://github.com/qt/qtbase/blob/6.11/src/gui/kernel/qguiapplication.cpp
13. https://learn.microsoft.com/en-us/windows-hardware/manufacture/desktop/dpi-related-apis-and-registry-settings?view=windows-11
14. https://winaero.com/how-to-change-dpi-display-scaling-in-windows-11 , https://allthings.how/modify-custom-scaling-using-powershell/ (search excerpts)
15. https://bugreports.qt.io/browse/QTBUG-137092 , https://bugreports.qt.io/browse/QTBUG-119851 (search excerpts, the pages did not load)
16. https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-rdpbcgr/00f1da4a-ee9c-421a-852f-c19f92343d73
17. https://learn.microsoft.com/en-us/azure/virtual-desktop/rdp-properties
18. https://docs.vmware.com/en/VMware-Horizon-Client-for-Windows/2006/horizon-client-windows-user/GUID-7590B343-8ECF-450A-9245-0E30D8BE0633.html (search excerpt)
19. https://support.citrix.com/external/article/CTX270304/scaling-setting-on-vda-is-always-restore.html
20. https://github.com/chromium/chromium/blob/main/remoting/host/resizing_host_observer.h
21. https://support.anydesk.com/docs/display.md
22. https://support.parsec.app/hc/en-us/articles/32361400566804-Changing-the-Resolution-of-the-Video-Stream (403, search excerpt only)
23. https://support.logmeininc.com/ja/pro/help/logmein-t-app-ip-display-resolution (search excerpt)
24. https://help.islonline.com/1906626 (search excerpt)
25. https://support.jumpdesktop.com/hc/en-us/articles/360036955511-How-do-I-prevent-Jump-from-changing-my-screen-resolution (search excerpt)
26. https://screenconnect.product.connectwise.com/communities/1/topics/4500-revert-the-resolution-when-the-session-is-end
27. https://community.teamviewer.com/English/discussion/52615/screen-resolution-on-remote-computer-not-restored-at-sessions-end (body did not load)
28. https://github.com/ClassicOldSong/Apollo/blob/master/src/process.cpp
29. https://learn.microsoft.com/en-us/windows-hardware/drivers/display/iddcx1.4-updates-for-console-and-remote-idds (search excerpt)
30. https://learn.microsoft.com/en-us/troubleshoot/windows-server/shell-experience/dpi-adjustment-unavailable-in-rdp

## 10. Helper files next to this one (scratchpad only)

`scale-win-probe.py` (GET-only probe), `scale-win-registry.py`, `scale-win-awareness.py`, `scale-win-pe.py` (PE reader), `scale-win-reprobe.py` (session start times from logs), `re/*.txt` (disassembly dumps: `pcd-*` Settings, `kb-*` win32kbase, `kf-*` win32kfull, `dxg-*` dxgkrnl).
