<div align="center">

<img src="./src/ui/meridian.svg" alt="" width="120">

# Meridian Desk

**One download. Every computer can control, and be controlled.**

A remote desktop app for Windows and macOS. It merges three open-source projects into one install:
Tailscale for the private network, Sunshine for streaming the screen, and Moonlight for viewing and controlling it.
You don't install or configure any of them separately, and you don't need RustDesk.
Built for families and small teams who want to help each other's computers without a port-forwarding guide.

<br>

![Windows](https://img.shields.io/badge/Windows-10%20%2F%2011%20x64-0078D4?style=flat&logo=windows&logoColor=white)
![macOS](https://img.shields.io/badge/macOS-Apple%20silicon-000000?style=flat&logo=apple&logoColor=white)
![Go](https://img.shields.io/badge/Go-1.27-00ADD8?style=flat&logo=go&logoColor=white)
![C++](https://img.shields.io/badge/C%2B%2B-23-00599C?style=flat&logo=cplusplus&logoColor=white)
![Qt](https://img.shields.io/badge/Qt-6.11%20QML-41CD52?style=flat&logo=qt&logoColor=white)
![Version](https://img.shields.io/badge/version-0.1.57-blue?style=flat)
![License](https://img.shields.io/badge/license-GPL--3.0-lightgrey?style=flat)

<br>

[Overview](#-overview) · [Screenshots](#-screenshots) · [Features](#-features) · [Download](#-download) · [How It Works](#-how-it-works) · [Repository Layout](#-repository-layout) · [Build](#-build-from-source) · [Tests](#-tests) · [Status](#-status)

**English** · [简体中文](./README.zh-CN.md)

<br>

<picture><source media="(prefers-color-scheme: dark)" srcset="./docs/images/devices-dark.png"><img src="./docs/images/devices-light.png" alt="Device list: your computers, with direct, relayed and offline states" width="860"></picture>

</div>

---

## 📌 Overview

The usual "help mom with her computer" setup takes three apps, three logins and a page of settings:
a VPN so the two machines can reach each other, a streaming host on the remote machine, and a client on yours.
Meridian Desk ships all three as one app, compiled from source, with one sign-in.

- **Install once, both roles.** Every computer can control others and can be controlled. Whether it may be controlled is one switch in the sidebar.
- **Sign in with your Tailscale account.** Computers on the same account find each other and pair on their own. No PINs, no IP addresses.
- **Share with people outside your account.** You share a computer with someone. The first time they connect, the person at that computer says yes or no.
- **No account? Use a connect code.** On networks with public IPv6, a connect code plus a PIN reaches the other computer directly, without Tailscale.

---

## 🖼 Screenshots

The interface is in Chinese and follows the system light or dark mode. Computers and files shown are samples.

<table>
<tr>
<td width="50%" valign="top"><img src="./docs/images/control-center.png" alt="Control Center menu"><br><b>Control Center</b>, in the remote window's title bar: picture quality, displays, display scaling, file transfer, full screen, disconnect</td>
<td width="50%" valign="top"><img src="./docs/images/file-transfer.png" alt="File transfer window"><br><b>File transfer</b>: this computer on the left, the remote one on the right, with pause and resume</td>
</tr>
<tr>
<td width="50%" valign="top"><picture><source media="(prefers-color-scheme: dark)" srcset="./docs/images/shares-dark.png"><img src="./docs/images/shares-light.png" alt="Shares page"></picture><br><b>Shares</b>: invite someone to control this computer, and see who connected</td>
<td width="50%" valign="top"><picture><source media="(prefers-color-scheme: dark)" srcset="./docs/images/settings-dark.png"><img src="./docs/images/settings-light.png" alt="Settings page"></picture><br><b>Settings</b>: allow control, keep awake, privacy mode, default picture quality</td>
</tr>
</table>

---

## ✨ Features

**Connecting**
- Built-in Tailscale sign-in, with the app's own waiting page while the browser finishes
- Device list: direct, relayed (with latency) or still setting up a direct connection, offline "last seen", and a warning for incompatible versions
- Shares: share a computer with another account, see who connects, revoke at any time
- Rename a computer in the app; the name syncs to Tailscale
- Detects proxy apps' virtual network adapters (Clash TUN mode and others) and explains how to route around them
- On a Mac with a full-tunnel VPN on, the connection uses Wi-Fi or Ethernet, so it can stay direct
- Cancel at any step while connecting
- iPhone: pair the official Moonlight app with a PIN

**While controlling**
- Low-latency streaming; picture quality follows the remote screen's resolution
- Switch between the remote computer's displays, and change their scaling; it goes back when you disconnect
- Clipboard in both directions, images included
- Control Center in the remote window's title bar; a file transfer window with both computers side by side, for files and folders in both directions
- System shortcuts such as Alt+Tab go to the remote computer while the pointer is on its picture, and to yours when it is on the toolbar
- Windows ↔ Mac keyboard: Ctrl and Command are swapped so copy and paste work as expected; Caps Lock switches the Mac's input method
- In full screen, a toolbar you can drag along the top edge; its position is remembered

**On the computer being controlled**
- An allow-control switch; turning it off ends the current session immediately
- Streams start only after the app on that computer has confirmed the session (an admission state machine, model-checked)
- Wakes the display before streaming, so a sleeping screen doesn't fail the connection
- Reachable at the Windows login screen and lock screen; starts with the computer
- Privacy mode on Windows: the local screen shows a full-screen "AI at work" cover while the remote side sees the real desktop
- Keeps the computer awake while it can be controlled
- Fallback remote desktop (RDP / VNC, including a built-in VNC viewer for Windows → Mac) when streaming isn't possible

**Keeping it running**
- A watchdog restarts the streaming process, and you can restart it remotely
- Reconnects on its own after network changes
- Reminders when the network sign-in is about to expire
- Signed updates from inside Settings; after updating you stay signed in

---

## 📦 Download

Pick the one for your computer; each link downloads the latest version (the releases repository is private, so sign in to a GitHub account that has access first):

| Computer | Download | Requires |
|---|---|---|
| Windows | [Meridian-Desk-win-x64.msi](https://github.com/Rickiesmr/meridian-desk-releases/releases/latest/download/Meridian-Desk-win-x64.msi) | Windows 10 / 11, 64-bit |
| Mac | [Meridian-Desk-mac-arm64.dmg](https://github.com/Rickiesmr/meridian-desk-releases/releases/latest/download/Meridian-Desk-mac-arm64.dmg) | Apple silicon, macOS 14.4 or later |

Older versions and release notes are on the [Releases page](https://github.com/Rickiesmr/meridian-desk-releases/releases). Once installed, updates come from inside Settings.

---

## 🔁 How It Works

Three processes per computer. The network service is the single owner of permissions, sessions and local data.

```
 your computer                                          the other computer
 ─────────────                                          ──────────────────
 meridiandesk (UI, Moonlight fork)                           meridiandesk --agent (background mode)
   │  ipc.Connect                                         ▲ shows prompts, confirms the session
   ▼                                                      │
 meridiandesk-svc (Go, embeds tailscaled) ── peer.RequestControl ──► meridiandesk-svc
                                        over the tailnet          │ WhoIs → admission state machine
                                                                  │ one-time stream grant
   ◄────────────── video / input (Moonlight protocol) ─────────── meridiandesk-host (Sunshine fork)
                                                                    calls hostctl.AuthorizeStream
                                                                    on every stream start
```

- **`meridiandesk-svc`** runs as a Windows service (SYSTEM) or a macOS LaunchDaemon (root). It embeds `tailscaled`, speaks the device-to-device protocol on the tailnet, and decides who may connect.
- **`meridiandesk-host`** is the Sunshine fork. It no longer uses PIN pairing between our own apps: each stream asks the network service for permission.
- **`meridiandesk`** is the Moonlight fork with a new QML interface. When the window closes it keeps running in background mode, which shows the allow prompt and reads and writes files for the controlling side.
- Contracts live in `src/protocol/`: `peer.proto` (device to device), `ipc.proto` (UI ↔ service), `hostctl.proto` (streaming process ↔ service).

Design notes: [`specs/001-一体化远控/design.md`](specs/001-一体化远控/design.md). Architecture decisions: [`docs/adr/`](docs/adr/).

---

## 📁 Repository Layout

| Path | What's there |
|---|---|
| `src/svc/` | Network service in Go: admission, sessions, watchdog, local settings, device protocol |
| `src/host/` | Glue that the Sunshine fork links in: stream authorization, display wake, macOS helpers |
| `src/app/`, `src/ui/` | The app on top of moonlight-qt: C++ models and the QML interface |
| `src/protocol/` | Protobuf contracts and error codes |
| `upstream/` | Forks of tailscale, sunshine and moonlight-qt as submodules; every patch is listed in `upstream/PATCHES.md` |
| `packaging/` | Windows MSI (WiX) and macOS pkg layouts |
| `tools/build/` | Build and packaging scripts |
| `tools/check/` | Checks that enforce the engineering standards |
| `tests/acceptance/` | Acceptance tests, written against the requirements before the code |
| `specs/` | One folder per requirement: spec, design, evidence from real machines |
| `docs/` | Roadmap, glossary, design system, standards, ADRs |

---

## 🚀 Build from Source

> [!NOTE]
> The three forks are private submodules. Without access, `tools/build/mac_upstreams.sh` rebuilds them from the
> official baseline tags plus the patch copies in `upstream/patches/`.

**Windows**: Visual Studio 2022 (MSVC) for the UI, MSYS2 UCRT64 for Sunshine, Go 1.27, Python 3.12, WiX.

```powershell
cmd /c tools\build\moonlight.cmd                      # UI (qmake + MSVC)
$env:MSYSTEM='UCRT64'; C:\msys64\usr\bin\bash.exe -lc "bash tools/build/sunshine.sh"
python tools/build/package_win.py                     # → dist/Meridian-Desk-<version>-win-x64.msi
```

Signing uses the certificate named by `MERIDIANDESK_SIGN_THUMBPRINT`. Step-by-step notes, release certificate and update manifest: [`docs/system/runbook.md`](docs/system/runbook.md).

**macOS** (Apple silicon only): Homebrew `go cmake ninja qt protobuf …`. CMake must be 3.x; 4.x can't build Sunshine's bundled Boost.

```bash
tools/build/mac_upstreams.sh
MERIDIANDESK_CMAKE=/path/to/cmake3 tools/build/package_mac.sh   # → dist/Meridian-Desk-<version>-mac-arm64.pkg
```

Only the network service and tailscaled, for quick iteration:

```bash
cd src/svc && go build -o ../../build/ ./cmd/meridiandesk-svc
cd upstream/tailscale && go build -o ../../build/ ./cmd/tailscaled
```

---

## 🧪 Tests

```bash
python tools/test.py            # checks → protocol contracts → gofmt / vet / go test → acceptance tests
python tests/acceptance/run.py  # acceptance tests only
```

- The acceptance tests were written from the requirements and locked before implementation. Each business action goes through `tests/acceptance/driver.py`, which runs the real network service against a fake tailnet.
- The admission state machine has an exhaustive model check (`specs/001-一体化远控/verification/`) covering network loss, crashes, revoked shares, lock/unlock and log-out.
- "Done" needs evidence from real machines. Each requirement keeps it in `specs/NNN-*/evidence.md`, with screenshots and logs in `evidence/`.

---

## 🗺 Status

Version **0.1.57**: Windows and macOS (Apple silicon) control each other, tested on real machines.

- [x] Windows MSI with its own installer screens: install to any drive, upgrade in place and stay signed in
- [x] macOS pkg with a guide for the Screen Recording and Accessibility permissions
- [x] Cross-platform keyboard (Ctrl/Command swap, Caps Lock input switch), clipboard and file transfer
- [ ] Privacy mode on macOS: macOS screen capture ignores `NSWindowSharingNone`, so it needs a different approach
- [ ] Remote password entry on a locked Mac, verified on hardware
- [ ] Optional auto-start and uninstall, checked on a clean Windows PC
- [ ] Developer ID signing and notarization for macOS

---

## 📄 License

GPL-3.0, inherited from [Sunshine](https://github.com/LizardByte/Sunshine) and [Moonlight](https://github.com/moonlight-stream/moonlight-qt).
[Tailscale](https://github.com/tailscale/tailscale) is BSD-3-Clause. Meridian Desk is an independent project, not affiliated with any of them.
