# Changing the display scale of a macOS host from code

Research notes. Date 2026-12-22. Repo at commit daf3335 (0.1.49). Test Mac: MacBook Pro 13-inch M1 (MacBookPro17,1), macOS 27.2.1 (26B131), SDK 27.2, only the built-in panel attached.

Marks used below
- [V] verified by reading the file or by probe output shown here
- [I] inference from verified facts
- [U] unknown, not settled

Nothing in the repo was changed. No display mode or setting was changed on any machine; no setter was ever called. All probe folders I made on the Mac (`/tmp/mdnote-modes`, `/tmp/mdnote-scale8`, `/tmp/mdnote-scale9`) are deleted. (`/tmp/mdnote-enc` on the Mac is not mine; I left it.)

Short answer
1. Public CoreGraphics is enough to list the steps. On this M1 the four steps System Settings shows are 1024x640, 1280x800, 1440x900 (Default), 1680x1050, all HiDPI.
2. Public CoreGraphics is enough to set one. Our host process (LaunchAgent in the user's Aqua session) is the right process. I found no permission or prompt for it, but I did not test the call.
3. Our capture does not notice a mode change. It should keep running, but a rebuild plus a reopen at the new size is needed for a sharp picture and to be safe when the new backing is smaller than the stream.
4. The host reports backing-store PIXELS (2880x1800 today), not points and not panel pixels.
5. Restore at the real end of the session, and set with `kCGConfigureForAppOnly` so that a dead host reverts by itself.


## 1. Listing modes and the 4-5 steps

### 1.1 Probe output on the M1 [V]

`scale-mac-probe1.c`, `scale-mac-probe9.c`

```
CGDisplayBounds 0,0 1440x900   CGDisplayPixelsWide/High 1440x900   panel 287x179 mm

options = NULL : 3 modes, all 1x. The CURRENT mode is not in this list.
  id=5 1920x1200 x1  io=0x00000003
  id=6 2048x1280 x1  io=0x00000003
  id=7 2560x1600 x1  io=0x02000003   native flag

{ kCGDisplayShowDuplicateLowResolutionModes : true } : 8 modes, all usable-for-desktop = 1, all 60 Hz
  id  points      pixels      scale io          System Settings
  0   960x600     1920x1200   2x    0x00000003  only under "Show all resolutions"
  1   1024x640    2048x1280   2x    0x00000003  step 1  "Larger Text" end
  2   1280x800    2560x1600   2x    0x02000003  step 2  (panel 1:1, native flag)
  3   1440x900    2880x1800   2x    0x00000007  step 3  Default flag 0x4, CURRENT
  4   1680x1050   3360x2100   2x    0x00000003  step 4  "More Space" end
  5   1920x1200   1920x1200   1x    0x00000003  only under "Show all resolutions"
  6   2048x1280   2048x1280   1x    0x00000003  only under "Show all resolutions"
  7   2560x1600   2560x1600   1x    0x02000003  only under "Show all resolutions"
```

What this means
- `options = NULL` is useless on a Retina panel: it hides every HiDPI mode, also the one in use. The dictionary with `kCGDisplayShowDuplicateLowResolutionModes = true` is required. The key exists since 10.8 (`CGDirectDisplay.h:137`), Apple's docs page has no description for it.
- `CGDisplayModeGetWidth/Height` = points (`CGDirectDisplay.h:164-172`), `CGDisplayModeGetPixelWidth/Height` = pixels of the backing store (`:222-230`). HiDPI mode = pixel width is 2x point width.
- `CGDisplayPixelsWide` is documented as pixels but returned 1440, i.e. points, for the HiDPI mode.
- `CGDisplayModeIsUsableForDesktopGUI` was true for all 8. It does not separate the steps from the rest here; keep it as a safety filter only.
- Default ("recommended") mode: IOKit flag `kDisplayModeDefaultFlag 0x4` (`IOGraphicsTypes.h`, second enum after line 160). Panel pixels: `kDisplayModeNativeFlag 0x02000000`. Both read with `CGDisplayModeGetIOFlags`.

### 1.2 Which ones System Settings shows, and how I decided [V]

System Settings > Displays (`/System/Library/ExtensionKit/Extensions/DisplaysExt.appex`) gets its list from the private `MonitorPanel.framework` (class `MPDisplay`). Three independent checks:

1. The framework's own getters on this Mac (`scale-mac-probe3.m`): `modesOfType:0` returns exactly 1680x1050, 1440x900, 1280x800, 1024x640, all 2x. `modesOfType:5` returns all 8. `modeNumber` equals `CGDisplayModeGetIODisplayModeID` for all 8.
2. Disassembly of the extension (`scale-mac-stubs.py`): every `modesOfType:` call passes 0; `resolutionsOfType:` passes 0 or 5 (one call passes a register I did not trace). So 0 = the thumbnails, 5 = "Show all resolutions".
3. The rule itself, decoded from `-[MPDisplay bucketizeDisplayModes]` (`scale-mac-probe5..7.m`, `scale-mac-monitorpanel-selectors.txt`):

```
ref    = default mode (native mode if the display is flagged 4K)
floor  = 640 points high (640 * aspect when rotated by 90 or 270 degrees)
target = ref pixel height / ref dpi * 110        # the height at which the panel looks like 110 ppi
base   = best user mode in the bucket target +- target/12, moving down, then up, until one is found
step   = base height / 6
walk up and down from base in these steps, one best mode per bucket
candidates must have |aspect - default aspect| <= 0.01, and their point size must fit into ref's pixel size
pass 1: keep modes with scale > 1 and (dpi / scale) < 180, stop when more than 4 are kept   -> at most 5
pass 2: only if fewer than 4 were kept: add 1x modes that have no HiDPI twin
```

`scale-mac-steps.py` re-implements it. It gives the 4 steps above from the 8 modes read here, and the five sizes users published for the 14-inch notch model (1024x665, 1147x745, 1352x878, 1512x982, 1800x1169; https://forums.macrumors.com/threads/cant-get-full-resolution-from-14-inch-screen.2323120). Not checked against an external display.

960x600 is dropped because 600 < 640. So a rule with public API only is enough on this Mac [V, `scale-mac-probe9.c`]:

```
keep if usable && pixelWidth == 2*width && |aspect - aspect(default)| <= 0.01 && height >= 640 && same refresh rate as now
```

Output of that probe:

```
panel (native flag): 2560x1600 px; default: 1440x900 pt; current: 1440x900 pt / 2880x1800 px
step 1: 1024 x 640 [Larger Text]  -> stream 2048x1280
step 2: 1280 x 800  -> stream 2560x1600
step 3: 1440 x 900 (Default) <== current  -> stream 2880x1800
step 4: 1680 x 1050 [More Space]  -> stream 3360x2100
```

A 4K or 5K monitor has many more HiDPI modes, so there the thinning in `scale-mac-steps.py` is needed to end up with at most five.

Second source for the four 13-inch sizes: https://everymac.com/systems/apple/macbook_pro/macbook-pro-retina-display-faq/macbook-pro-retina-display-hack-to-run-native-resolution.html

### 1.3 Labels [V]

From the `Localizable.loctable` files of DisplaysExt and MonitorPanel on this Mac:

| English | Simplified Chinese |
|---|---|
| Larger Text | 更大字体 |
| Default / "%@ (Default)" | 默认 / "%@（默认）" |
| More Space | 更多空间 |
| Show all resolutions | 显示所有分辨率 |
| "%@ × %@ (low resolution)" | "%@ × %@（低分辨率）" |

There is no "Looks like ..." string in these two English tables any more. macOS 27 writes just "1440 × 900 (Default)". For our UI: a row of steps with "更大字体" at the left end and "更多空间" at the right end; under each step "1440 × 900（默认）". "看起来像 1440 × 900" is fine as a tooltip.

### 1.4 What each step costs the stream

Backing pixels are what we capture and encode. Bitrate = `StreamingPreferences::getDefaultBitrate` (`upstream/moonlight-qt/app/settings/streamingpreferences.cpp:367-421`) at 60 fps, which `applyNativeQuality` uses (`scale-mac-bitrate.py`).

| Step | Stream size | MP | vs today | default bitrate |
|---|---|---|---|---|
| 1024x640 | 2048x1280 | 2.62 | 51% | 27 Mbps |
| 1280x800 | 2560x1600 | 4.10 | 79% | 44 Mbps |
| 1440x900 (today) | 2880x1800 | 5.18 | 100% | 53 Mbps |
| 1680x1050 | 3360x2100 | 7.06 | 136% | 69 Mbps |

Today's default already encodes 27% more pixels than the panel has (2880x1800 against 2560x1600). A 4K monitor set to "looks like 2560x1440" has a 5120x2880 backing (14.7 MP), "looks like 3008x1692" 6016x3384 (20.4 MP) [arithmetic; not seen on a real monitor].


## 2. Setting the mode

### 2.1 Calls and lifetimes [V, SDK header]

`CoreGraphics/CGDisplayConfiguration.h`: `CGBeginDisplayConfiguration` -> `CGConfigureDisplayWithDisplayMode(config, display, mode, NULL)` (57-72) -> `CGCompleteDisplayConfiguration(config, option)` (150-179).

| option | value | lasts | our use |
|---|---|---|---|
| kCGConfigureForAppOnly | 0 | until the calling process ends, then back to the session or permanent setting | recommended |
| kCGConfigureForSession | 1 | until logout | a crashed host would leave the Mac changed |
| kCGConfigurePermanently | 2 | saved for the user | only for a "keep this scale" choice |

- The header says completing can fail for an unsupported mode or when another app runs full screen (167-168).
- `CGDisplaySetDisplayMode` (`CGDirectDisplay.h:147-162`) is the one-call form and also lasts only for the life of the program.
- `CGRestorePermanentDisplayConfiguration` (181-185) resets everything, also what others changed; use an explicit "set the old mode" instead.
- Mode change in a mirror set also changes the other displays (57-66).
- Apple's archive guide: the displays fade during such a transaction, and app-only is the usual scope. https://developer.apple.com/library/archive/documentation/GraphicsImaging/Conceptual/QuartzDisplayServicesConceptual/Articles/DisplayTransactions.html

Precedents
- RustDesk `setDisplayToMode` (https://github.com/rustdesk/rustdesk/blob/master/src/platform/macos.mm): begin / configure / complete with kCGConfigureForSession; lists with the duplicate-low-resolution key.
- Chrome Remote Desktop `desktop_resizer_mac.cc` (https://chromium.googlesource.com/chromium/src/+/refs/heads/main/remoting/host/desktop_resizer_mac.cc): `CGDisplaySetDisplayMode` (program lifetime), list without the key, only when there is exactly one display.

### 2.2 Which process

- Our host is a LaunchAgent. The plist writer sets `LimitLoadToSessionType = Aqua`, `RunAtLoad` false, `KeepAlive` false [V `src/svc/cmd/meridiandesk-svc/service_darwin.go:46-49,85-114`; the installed plist matches]. The root service starts it with `launchctl kickstart -kp gui/<uid>/com.meridiandesk.host` for the user who owns `/dev/console` [V `host_darwin.go:35-59`].
- So it runs as the logged-in user inside the GUI session. Apple TN2083 says Aqua agents have all GUI services, and that daemons must not talk to the window server. The set call therefore belongs in the host, not in the root Go service. https://developer.apple.com/library/archive/technotes/tn2083/_index.html
- Not sandboxed, no entitlements [V codesign].
- At the login window with nobody logged in there is no host (`host_darwin.go:41-43`), so no scale control either.

### 2.3 Permission or prompt

- [V] TCC on this Mac knows 43 `kTCCService*` names with prompt texts (Accessibility, ScreenCapture, RemoteDesktop, ...). None is about display configuration or resolution.
- [V] RustDesk's list of macOS permissions is Accessibility, Screen Recording and, for some versions, Input Monitoring; nothing for the resolution change it offers. https://rustdesk.com/docs/en/client/mac/
- An App Store app, therefore sandboxed, changes resolutions: https://apps.apple.com/app/easyres/id688211836
- [I, strong] No permission, no prompt. I found no Apple page that says so in words, and I did not run the call because mode changes were off limits.

### 2.4 No event loop on the main thread [V]

`SUNSHINE_ENABLE_TRAY=OFF` (`tools/build/package_mac.sh:71`) makes `mainThreadLoop` skip the run loop (`upstream/sunshine/src/main.cpp:159-172`). The header says a `CGDisplayRegisterReconfigurationCallback` is delivered while the app listens for events, or inside the call for the program that makes the change (`CGDisplayConfiguration.h:187-238`). So do not build on that callback for changes made by others; poll `CGDisplayCopyDisplayMode`. Polling works in our host: its "已回报显示器 1 块" lines at 18:14:49, 18:17:11, 18:17:41 and 18:19:14 follow the display off/on lines of `pmset -g log` (18:14:48, 18:17:10, 18:17:41, 18:19:13) on 2026-12-21.


## 3. Effect on a running stream

### 3.1 How the capture size is chosen [V]

```
upstream/sunshine/src/platform/macos/av_video.m
 195  CGDisplayModeRef mode = CGDisplayCopyDisplayMode(displayID);
 203  self.frameWidth = (int) CGDisplayModeGetPixelWidth(mode);          // backing pixels, read once
 290  SCStreamConfiguration *config = ...
 291  config.width = self.frameWidth;  292  config.height = self.frameHeight;
 293  config.minimumFrameInterval ...  294 pixelFormat  295 showsCursor = NO  296 queueDepth = 6
      (scalesToFit, destinationRect, sourceRect, captureResolution are never set)

upstream/sunshine/src/platform/macos/display.mm
 275  display->width = display->av_capture.frameWidth;                    // used for the mouse mapping
 283  [display->av_capture setFrameWidth:config.width frameHeight:config.height];   // VideoToolbox: the CLIENT's size
```

So ScreenCaptureKit is asked for the size the client requested. The encoder always gets frames of that size; it does not see a mode change.

### 3.2 Is a mode change noticed? No [V by reading]

- The 1-second timer (`av_video.m:326-335`) calls `refreshFilter` (144-161), whose key holds only our app's process and window ids (`md_content_filter`, 60-93). Geometry is not part of it.
- Capture is rebuilt only when the system stops the stream: `didStopWithError` -> `finish:YES` (182-185) -> `display.mm:114-116` returns `capture_e::reinit` -> `video.cpp:1762-1823` rebuilds the display object without dropping the client, then `capture_async` sends a new touch port (`video.cpp:2959`) and makes a new encoder.
- `display.mm:108-109` waits with no timeout. If the old stream went silent without an error, nothing would wake it. `mail::switch_display` does not help then: it is looked at only when a frame arrives (`video.cpp:1744-1748`).
- `libdisplaydevice` is compiled in, but `configure_display` is off by default, and `revertSettings` returns at once without a saved state (`settings_manager_revert.cpp:14-18`), so it will not undo our change when the stream is reopened.

Other programs
- WebRTC compares the desktop geometry on every frame and, on a change, gets new shareable content, a new filter and a new configuration for the running stream: https://webrtc.googlesource.com/src/+/refs/heads/main/modules/desktop_capture/mac/screen_capturer_sck.mm
- RustDesk checks once a second and rebuilds the capture: https://raw.githubusercontent.com/rustdesk/rustdesk/master/src/server/video_service.rs
- OBS and Chromium do not reconfigure a display capture.
- Upstream Sunshine merged its own ScreenCaptureKit capture on 2026-11-11 (https://github.com/LizardByte/Sunshine/pull/5511). It too reads the mode once and never checks it again (https://raw.githubusercontent.com/LizardByte/Sunshine/master/src/platform/macos/sc_capture.mm). Our base is v2026.914.233613 (`upstream/PATCHES.md:10`), so we do not have it.

### 3.3 What the picture does

| Change | Backing | Into a 2880x1800 stream | Expected |
|---|---|---|---|
| to 1680x1050 | 3360x2100 | scaled down | fills the frame, slightly soft [I] |
| to 1280x800 | 2560x1600 | has to be scaled up | [U] |
| to 1024x640 | 2048x1280 | has to be scaled up | [U] |

All four steps are 16:10, so there are no bars from the aspect ratio.

Upscaling is the one open point:
- For it: the header and Apple's docs say `destinationRect` defaults to the whole output surface, for display streams too (`SCStream.h:291-294`, https://developer.apple.com/documentation/screencapturekit/scstreamconfiguration/destinationrect.md).
- Against it: `scalesToFit` is documented for single-window capture and says that without it the output only gets scaled down (`SCStream.h:257-259`). In https://developer.apple.com/forums/thread/725283 someone who asked for twice the size on a non-Retina display got the picture in the upper-left corner (type of capture not stated, no answer from Apple).
- If it is not scaled up: black at the right and bottom, and the mouse is off, because `make_port` (`video.cpp:2548-2593`) assumes the picture fills the frame.

Cheap insurance: set `scalesToFit = YES` and a computed `destinationRect`.

### 3.4 Mouse [V by reading]

- `make_port` maps by ratio with the pixel size read when the display object was made; `client_to_touchport` (`input.cpp:732-778`) turns the client position into that space; `abs_mouse` passes position plus space size (`virtualhid_input.cpp:802-814`).
- `macos_backend.cpp:356-379` maps by ratio onto `CGDisplayBounds`, which is read again for every event (691, 723).
- So absolute mouse stays right after a scale change as long as the aspect ratio is the same and the picture fills the frame. After a rebuild the port is sent again anyway.
- Relative mouse moves in points (715-720), so the same hand movement covers more or less of the screen after a change.
- Existing limit: the target is `CGMainDisplayID()` taken when the backend is created (387). With two displays the mouse always goes to the main one.

### 3.5 What to do so the stream survives

1. Host: set the mode in its own thread (the callback thread must not block, `meridiandesk_host.h:35`; `submit_pin` in `main.cpp:485-496` is the pattern). Wait until `CGDisplayCopyDisplayMode` reports the new mode.
2. Host capture: in the 1-second timer compare the mode's pixel size with the one stored at start; if it differs, `finish:YES`. That takes the existing rebuild path. This also covers a change made by hand in System Settings.
3. After the change retry the lookup for up to 2 s before the AVCaptureScreenInput fallback (`av_video.m:347-359`): if the display is missing from the shareable content for a moment, the fallback starts and the privacy cover becomes visible to the controller. Upstream retries three times, one second apart.
4. Controller: reopen the stream at the new size with the existing `changeQuality` (`sessionmodel.cpp:604-616`). A new session gets a new capture thread and a new display object (`video.cpp:2915, 3690-3714`), so size, mouse port and encoder are right from the start.

Cost of 4 on the Mac host, from a real connect (`logs/mac-host/sunshine.log.1`, 2026-12-21): encoder test 18:38:30.109 -> 31.179 = 1.07 s, session 31.407, client connected 31.460, encoder made by 31.463. The test runs on every open because `needs_encoder_reenumeration()` returns true on macOS (`display.mm:312-315`, used at `video.cpp:3302`). About 1.5 to 2 s without picture in total [I]. Caching the result would save about 1 s.


## 4. What the host reports today

- [V] `main.cpp:499-517` fills width/height from libdisplaydevice; `mac_api_layer.cpp:600-609` takes them from `CGDisplayModeGetPixelWidth/Height` of the current mode. Host log: `resolution 2880x1800`, `resolution_scale 100/100`. So: backing pixels. Points (1440x900) and panel pixels (2560x1600) are not reported, and the scale field is always 100% because it divides points by points (`mac_api_layer.cpp:669-682`).
- [V] Name: the host sends no name. The service names displays "显示器 N（主）" (`src/svc/node/session.go:45-59`; `hostctl.proto:169`). Sunshine's own name for it is the number "1".
- [V] Messages: `hostctl.proto:164-179`, `peer.proto:157-168`, `ipc.proto:215-226`; fields index, primary, width, height in pixels. No points, no scale, no list of steps.
- [V] Timing: once after subscribing, then every 10 s if changed (`meridiandesk_host.cpp:103-148, 241, 284-286`). During a session `list_displays` returns nothing (`main.cpp:500-502`). The stated reason is Windows desktop duplication; on the Mac the listing only uses CoreGraphics getters.
- [V] Controller: `m_displays` is copied once at connect (`sessionmodel.cpp:226`), `applyNativeQuality` (180-194) uses its width/height and `max(own default, getDefaultBitrate)`.

After a change the next connection's "native resolution" would be 2048x1280, 2560x1600, 2880x1800 or 3360x2100. In a running session nothing is updated, neither on the host nor on the controller.

- [V] Connections by code: the controller starts with no display list (`sessionmodel.cpp:207-212`), `Grant` has none (`ipc.proto:326-335`), and status subscription is closed on the public entry (`direct.go:46-57`). So `applyNativeQuality` finds nothing and the saved default is used. A scale control there needs the list in `Grant` or in the reply of the new call.
- [V by reading] A sleeping display is online but not active, so it is reported as 0x0 and not primary (`mac_display_device_general.cpp:30-61`); `applyNativeQuality` then skips it.


## 5. Unusual displays

| Case | What the API gives | Basis |
|---|---|---|
| External display without HiDPI modes | Only modes with pixels == points, or HiDPI modes up to half the panel size (a 1440p monitor: 1280x720). System Settings then fills up with 1x sizes (pass 2 in 1.2). Our HiDPI rule returns 0 or 1 step. | rule [V]; mode list from https://github.com/bbhardin/A-Guide-to-MacOS-Scaled-Resolutions; not probed, no external display here |
| Mirroring | `CGDisplayIsInMirrorSet`, `CGDisplayMirrorsDisplay` (`CGDisplayConfiguration.h:279-348`). A mirrored display is online but may not be active, so our host reports it as 0x0. Setting a mode on one also changes the others. displayplacer says only the first display of the set takes a mode. | headers [V]; https://github.com/jakehilborn/displayplacer |
| Lid closed, no other display | macOS normally sleeps, so the host is not reachable. If it is awake there is no active display. | web sources, not tested |
| Unknown or vanished display id | `CGDisplayCopyAllDisplayModes` = NULL, `CGDisplayCopyDisplayMode` = NULL, bounds 0x0, but `CGDisplayIsActive/IsOnline/IsAsleep/...` = **-1**, which C treats as true. | probe8 [V] |
| Display id 0 | Behaves like the main display in every getter tried. | probe8 [V] |
| Headless Apple silicon desktop | a 1920x1080 1x framebuffer | https://astropad.com/blog/headless-mac-mini-setup-guide/ (search excerpt) |

```
probe8
main     id=1:    allModes=array(8) currentMode=mode bounds=0,0 1440x900 online=1  active=1  asleep=0  mirrors=0
null     id=0:    allModes=array(8) currentMode=mode bounds=0,0 1440x900 online=1  active=1  asleep=0  mirrors=0
missing  id=1234: allModes=NULL     currentMode=NULL bounds=0,0 0x0      online=-1 active=-1 asleep=-1 mirrors=4294967295
```

UI rule: fewer than two steps -> do not show the control.

A comment in an Apollo fork commit linked from Sunshine #5511 says AVCaptureScreenInput cannot capture a virtual display with the lid closed while ScreenCaptureKit can. That matters only if we ever add a virtual display.


## 6. Restore at the end?

| Product | What it does | Source |
|---|---|---|
| Apple Screen Sharing, High Performance | Makes 1 or 2 virtual displays and blanks the real ones; the panel's own mode is not touched. "Dynamic resolution" follows the window size, only with one virtual display. | https://support.apple.com/guide/remote-desktop/apdf8e09f5a9/mac , https://support.apple.com/guide/mac-help/mh14066/mac |
| Jump Desktop | Matches the client's resolution while connected, restores on disconnect; option to keep it | https://support.jumpdesktop.com/hc/en-us/articles/360033511572 (search excerpt, page blocked) |
| Astropad Workbench | Restores at session end | https://support.astropad.com/en/articles/14092704-why-does-my-mac-s-resolution-look-different-in-workbench |
| RustDesk | Stores the original once, restores when the last remote connection is gone | https://github.com/rustdesk/rustdesk/blob/master/src/server/connection.rs |
| Chrome Remote Desktop | Stores the original once, can restore when the session object goes away | https://chromium.googlesource.com/chromium/src/+/refs/heads/main/remoting/host/resizing_host_observer.cc |
| Parsec (Windows) | Reverts when all clients have left, unless it dies | https://support.parsec.app/hc/en-us/articles/32361400566804 (search excerpt, page blocked) |
| TeamViewer | Can change it; a user complains that it is not restored | https://community.teamviewer.com/English/discussion/52615/screen-resolution-on-remote-computer-not-restored-at-sessions-end |

Recommendation: restore, with these rules
- Remember the mode before our first change in a session, once.
- Restore at the real end. That is the host's `.kick` callback (`main.cpp:474-477`): `Machine.end()` sends `Kick` for every real end (`src/svc/admission/machine.go:420-433`, `src/svc/node/admission.go:98-99`). Also in `.lost` (518-520).
- Not in `stream_ended` (`stream.cpp:2263-2266`): it also fires for a quality change and starts the 60 s reconnect grace (`machine.go:193-198`).
- Only if the current mode is still the one we set. If the owner changed it by hand meanwhile, leave it.
- Set with `kCGConfigureForAppOnly`, so a crash or kill reverts without our code. The header promises this for termination; `SIGKILL` (`host_darwin.go:71`) is not tested.
- Remember the chosen step per remote device on the controller and apply it at the next connect. That gives the user "it stays as I set it" without leaving the Mac changed for the person in front of it.


## 7. Design sketch (not compiled)

```cpp
// src/host/meridiandesk_host_mac.{h,cpp}: C interfaces only, next to wake_display()
struct scale_step_t { uint32_t pt_w, pt_h, px_w, px_h; bool is_default, current; };
std::vector<scale_step_t> scale_steps(uint32_t display_id);              // rule in 1.2, thinned to 5
bool set_scale(uint32_t display_id, uint32_t pt_w, uint32_t pt_h);       // Begin / Configure / Complete(AppOnly), then wait for the mode
void restore_scale();                                                    // only if the current mode is still ours
```

Path, copying SwitchDisplay
`ToolbarPanels.qml` / `DisplayMenu.qml` -> `SessionModel::setDisplayScale` -> `ipc.proto` SetDisplayScale -> `ipcServer.SetDisplayScale` -> `peer.proto` SetDisplayScale (`direct.go:47` allow-list) -> `peerServer.SetDisplayScale` (`sameCaller`, `NO_DISPLAY`, repeat id as in `session.go:82-107`) -> `HostCommand` field 4 -> `meridiandesk_host.cpp:205-227` -> new callback in `main.cpp:473-524`.
`Display` messages get `repeated ScaleStep steps`. The host reports right after the change (make the early return in `main.cpp:500-502` Windows-only). `peerServer` waits for that report, at most 3 s, and answers with the new Display. The controller updates `m_displays` and calls `changeQuality` when `matchDisplay()` is on.

Windows hosts give percent (100/125/150...), Macs give sizes. The shared message should carry a label-free step list plus `is_default` and `current`, and let the UI write the text.

libdisplaydevice is not usable as it is: `getDisplayModes` and `setDisplayMode` list with `nullptr` options (`mac_api_layer.cpp:611-612, 708-709`), so on this Mac they reach only the three 1x modes.


## 8. How to settle the open points (needs the user's OK, about 5 minutes)

- T1, no code: during a running session to the Mac, pick another step by hand in System Settings, first 1680x1050, then 1024x640. Look at: does the picture go on, black margins, mouse accuracy, and the host log ("screen capture stopped", "capture reinit begins"). This answers most of section 3.
- T2, after the setter exists: `kill -9` the host after a change; the panel should go back by itself.
- T3: first call of the setter in the installed host: is there a prompt?


## 9. Seen on the way, outside my question

- Upstream's new capture uses a minimum frame interval of 0.9/fps, because an exact 1/fps beats against WindowServer's clock and drops frames, and queue depth 8 (sc_capture.mm, PR 5511). Ours is exactly 1/fps (`av_video.m:205, 293`) and 6 (296). Worth a test for Mac hosts.
- Upstream also has a native VideoToolbox encoder (`vt_encoder.mm`) and `max_stream_resolution` (https://github.com/LizardByte/Sunshine/pull/5512, merged 2026-11-15). Its author reports one host going from about 120 ms to about 35 ms processing latency when 4K HEVC is capped to 1440p.
- Upstream issue 5509 describes the endless wait that we still have at `display.mm:108-109`: https://github.com/LizardByte/Sunshine/issues/5509


## 10. Files in this folder

`scale-mac-probe1.c` mode lists; `probe2.m`, `probe3.m`, `probe4.m` MonitorPanel getters and strings; `probe5.m`..`probe7.m` trimming rule; `probe8.c` missing display; `probe9.c` public-API steps; `scale-mac-stubs.py` selector finder; `scale-mac-steps.py` rule re-implementation; `scale-mac-bitrate.py` bitrate table; `scale-mac-monitorpanel-selectors.txt` calls made by the rule.
