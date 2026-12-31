"""T-R046-3、T-R047-5：真的主界面走一遍控制中心和文件传输窗口（specs/001-一体化远控/spec.md R-046、R-047）。

两台真实组网服务（假组网）、被控端真的后台模式、控制端真的主界面，画面用开发用替身窗口。点“连接”→ 标题栏上出现「控制中心」、
位置在系统按钮左边、跟着窗口移动 → 菜单各项 → 文件传输窗口读得到两边 → 最小化、全屏来回 → 断开。
全部在看不见的桌面上：屏幕上不出现任何东西，不动系统的鼠标键盘；按钮按 Windows UI Automation 点（tools/dev/uia.ps1）。
先编过主界面（tools/build/moonlight.cmd）。用法：python tools/dev/control_center_smoke.py [存截图的文件夹]。退出码 0 = 全过。
"""
from __future__ import annotations

import ctypes as C
import os
import signal
import struct
import sys
import tempfile
import threading
import time
import uuid
import zlib
from ctypes import wintypes as W
from pathlib import Path

import fake_pair
from app_objects import ROOT, environment
from tray_quit_smoke import FakeNet, Proxy, build, k, launch, u, until

# 这台和它要控制的那几台；tabs_smoke.py 再加一台
PEERS = [("书房电脑", "win"), ("MacBook Pro", "mac")]
APP = ROOT / "build/mlq/app/release/Moonlight.exe"
POWERSHELL = Path(os.environ["WINDIR"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
gdi = C.WinDLL("gdi32")
u.GetWindowTextW.argtypes = [W.HWND, W.LPWSTR, C.c_int]
u.GetWindowRect.argtypes = [W.HWND, C.POINTER(W.RECT)]
u.GetWindowThreadProcessId.argtypes = [W.HWND, C.POINTER(W.DWORD)]
u.IsWindowVisible.argtypes = u.IsIconic.argtypes = [W.HWND]
u.SetWindowPos.argtypes = [W.HWND, W.HWND] + [C.c_int] * 4 + [W.UINT]
u.GetDC.argtypes, u.GetDC.restype = [W.HWND], W.HDC
u.ReleaseDC.argtypes = [W.HWND, W.HDC]
u.PrintWindow.argtypes = [W.HWND, W.HDC, W.UINT]
gdi.CreateCompatibleDC.argtypes, gdi.CreateCompatibleDC.restype = [W.HDC], W.HDC
gdi.CreateCompatibleBitmap.argtypes, gdi.CreateCompatibleBitmap.restype = [W.HDC, C.c_int, C.c_int], W.HBITMAP
gdi.SelectObject.argtypes = [W.HDC, W.HGDIOBJ]
gdi.GetDIBits.argtypes = [W.HDC, W.HBITMAP, W.UINT, W.UINT, C.c_void_p, C.c_void_p, W.UINT]
gdi.DeleteObject.argtypes, gdi.DeleteDC.argtypes = [W.HGDIOBJ], [W.HDC]


class Process(C.Structure):
    """PROCESSENTRY32W"""
    _fields_ = [("size", W.DWORD), ("usage", W.DWORD), ("pid", W.DWORD), ("heap", C.c_size_t), ("module", W.DWORD),
                ("threads", W.DWORD), ("parent", W.DWORD), ("priority", W.LONG), ("flags", W.DWORD), ("name", W.WCHAR * 260)]


def family(pid: int) -> list[int]:
    """主程序和它起的画面进程（每台被控电脑一个，specs/006）。"""
    snap, e, out = k.CreateToolhelp32Snapshot(2, 0), Process(size=C.sizeof(Process)), [pid]
    more = k.Process32FirstW(W.HANDLE(snap), C.byref(e))
    while more:
        if e.parent == pid and e.name == APP.name:
            out.append(e.pid)
        more = k.Process32NextW(W.HANDLE(snap), C.byref(e))
    k.CloseHandle(W.HANDLE(snap))
    return out


def windows(pid: int) -> dict[str, int]:
    """这个程序看得见的顶层窗口：标题 → 句柄。要在那张桌面上的线程里调。"""
    out: dict[str, int] = {}
    pids = family(pid)

    @C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
    def each(h, _):
        p, t = W.DWORD(), C.create_unicode_buffer(200)
        u.GetWindowThreadProcessId(h, C.byref(p))
        u.GetWindowTextW(h, t, 200)
        if p.value in pids and u.IsWindowVisible(h) and t.value:
            out[t.value.removesuffix(" - Meridian Desk")] = h  # Qt 给原生标题加了程序名
        return True
    u.EnumWindows(each, 0)
    return out


def rect(h: int) -> tuple[int, int, int, int]:
    r = W.RECT()
    u.GetWindowRect(h, C.byref(r))
    return r.left, r.top, r.right, r.bottom


def save(h: int, path: Path) -> None:
    """让窗口自己画一张存成 PNG（PrintWindow）：只有我们自己的窗口，不截屏幕。"""
    x0, y0, x1, y1 = rect(h)
    w, t = x1 - x0, y1 - y0
    dc = u.GetDC(None)
    mem, bmp = gdi.CreateCompatibleDC(dc), gdi.CreateCompatibleBitmap(dc, w, t)
    old = gdi.SelectObject(mem, bmp)
    u.PrintWindow(h, mem, 2)
    gdi.SelectObject(mem, old)
    head = C.create_string_buffer(struct.pack("<IiiHHIIiiII", 40, w, -t, 1, 32, 0, 0, 0, 0, 0, 0))
    raw = C.create_string_buffer(w * t * 4)
    gdi.GetDIBits(mem, bmp, 0, t, raw, head, 0)
    gdi.DeleteObject(bmp)
    gdi.DeleteDC(mem)
    u.ReleaseDC(None, dc)
    px = bytearray(w * t * 3)
    px[0::3], px[1::3], px[2::3] = raw.raw[2::4], raw.raw[1::4], raw.raw[0::4]
    rows = b"".join(b"\0" + bytes(px[i * w * 3:(i + 1) * w * 3]) for i in range(t))

    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, t, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""))


class Smoke:
    """在那张桌面上点一遍。"""

    def __init__(self, desktop: str, pid: int, d: Path, shots: Path | None):
        self.desktop, self.pid, self.d, self.shots, self.bad = desktop, pid, d, shots, 0

    def expect(self, ok, what: str) -> bool:
        print(("ok   " if ok else "FAIL ") + what, flush=True)
        self.bad += not ok
        return bool(ok)

    def uia(self, action: str, *names: str, title: str = "") -> str:
        """uia.ps1 要在同一张桌面上跑，才看得见那里的窗口。几个名字在一个 PowerShell 里接着做：这张桌面上的窗口拿不到激活，
        菜单按设计 1.5 秒后自己收，等不到下一个 PowerShell 起来"""
        pids = ",".join(map(str, family(self.pid)))
        out = self.d / f"uia-{uuid.uuid4().hex[:6]}.txt"
        one = "; Start-Sleep -Milliseconds 250; ".join(
            f"& '{ROOT / 'tools/dev/uia.ps1'}' -Action {action} -ProcId {pids} -Name '{n}' -Title '{title}'" for n in names or ("",))
        cmd = f"& {{ {one} }} *>&1 | Out-File -Encoding utf8 '{out}'"
        pi = launch(POWERSHELL, self.desktop, dict(os.environ), f' -NoProfile -ExecutionPolicy Bypass -Command "{cmd}"')
        k.WaitForSingleObject(pi.process, 30000)
        return out.read_text(encoding="utf-8-sig", errors="replace") if out.exists() else ""

    def click(self, *names: str) -> bool:
        # 窗口刚重新显示时，读屏接口要晚一点才登记里面的按钮（实测机器忙时碰得到；鼠标点不受影响）：第一个没找到就再等等
        r = until(lambda: (lambda x: x if f"not found: {names[0]}" not in x else "")(self.uia("invoke", *names)), 6) or f"not found: {names[0]}"
        ok = r.count("invoked") == len(names)
        if not ok:  # 没点到时留下当时有哪些窗口、哪些按钮
            print("     当时的窗口：", {t: rect(h) for t, h in windows(self.pid).items()})
            print("     当时的按钮：", [x.split("\t")[-1] for x in self.uia("names").splitlines() if "Button" in x])
        return self.expect(ok, "点" + "→".join(f"「{n}」" for n in names) + ("" if ok else f"：{r.strip()[-300:]}"))

    def window(self, title: str, seconds: float = 6):
        return until(lambda: windows(self.pid).get(title), seconds)

    def gone(self, title: str, seconds: float = 4) -> bool:
        return bool(until(lambda: title not in windows(self.pid), seconds))

    def shot(self, title: str, name: str) -> None:
        h = windows(self.pid).get(title)
        if self.shots and h:
            save(h, self.shots / f"{name}.png")

    def pill_in_title_bar(self, stream: int, what: str) -> None:
        def right():
            p, s = windows(self.pid).get("控制中心按钮"), rect(stream)
            if not p:
                return False
            a, dpr = rect(p), u.GetDpiForWindow(W.HWND(stream)) / 96
            return s[1] - 1 <= a[1] and a[3] <= s[1] + 40 * dpr and s[2] - 260 * dpr < a[2] < s[2] - 100 * dpr
        self.expect(until(right, 3), what)

    def run(self) -> None:
        main = self.window("Meridian Desk", 15)
        if not self.expect(main, "主窗口打开"):
            print(windows(self.pid))
            return
        time.sleep(2)
        self.before = len(family(self.pid))  # 里面有它自己拉起的后台模式
        self.click("MacBook Pro*")
        time.sleep(0.5)
        if not self.click("连接"):
            print(self.uia("names"))
            return
        title = "MacBook Pro（开发用替身画面）"
        stream = self.window(title, 15)
        if not self.expect(stream, "连上，出画面"):
            print(windows(self.pid), self.uia("names"))
            return
        self.expect(self.gone("Meridian Desk"), "出画面后设备列表收起来")
        self.pill_in_title_bar(stream, "标题栏上有「控制中心」，在系统按钮左边")
        self.shot("控制中心按钮", "1-标题栏按钮")
        self.shot(title, "1-串流窗口")
        self.expect(not any("工具条" in t for t in windows(self.pid)), "窗口模式下没有浮着的工具条")
        x, y, *_ = rect(stream)
        u.SetWindowPos(stream, None, x + 90, y + 70, 0, 0, 0x15)
        self.pill_in_title_bar(stream, "挪动窗口，按钮跟着走")

        self.click("控制中心", "显示器*")
        self.expect(self.window("控制中心"), "菜单打开，展开显示器")
        time.sleep(0.3)  # 刚展开就截会早一帧，左边那张卡片还没画上
        self.shot("控制中心", "2-菜单")
        still = not self.gone("控制中心", 2)  # 拿到激活就一直开着，拿不到 1.5 秒后自己收，两种都对
        self.click(*([] if still else ["控制中心"]), "切换下一个屏幕")
        self.expect(self.gone("控制中心", 1), "选完菜单收起")

        self.click("控制中心", "文件传输")
        files = "文件传输：MacBook Pro"
        self.expect(self.window(files), "文件传输窗口打开")
        names = until(lambda: (lambda n: n if n.count("个人文件夹") >= 2 else "")(self.uia("names", title=files)), 20) or ""
        self.expect(names.count("个人文件夹") >= 2 and names.count("下载") >= 2, "两边都列出常用文件夹和磁盘")
        self.shot(files, "3-文件传输窗口")

        self.click("控制中心", "最小化")
        self.expect(until(lambda: u.IsIconic(stream), 4) and self.gone("控制中心按钮"), "最小化：按钮一起收起")
        u.ShowWindow(W.HWND(stream), 9)
        self.pill_in_title_bar(stream, "从任务栏回来，按钮还在标题栏上")

        self.click("控制中心", "断开")
        self.expect(self.gone(title, 8) and self.gone("控制中心按钮") and self.gone(files), "断开：画面、按钮、文件传输窗口都关了")
        self.expect(self.window("Meridian Desk"), "回到设备列表")
        self.expect(until(lambda: len(family(self.pid)) <= self.before, 8), "画面进程退出了")


def main() -> int:
    shots = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else None
    if shots:
        shots.mkdir(parents=True, exist_ok=True)
    build()
    net, proxy, procs, apps, bad = FakeNet(), Proxy(), [], [], 1
    work = tempfile.TemporaryDirectory(prefix="meridiandesk-cc-")
    d = Path(work.name).resolve()
    desktop = "md-cc-" + uuid.uuid4().hex[:8]
    desk = u.CreateDesktopW(desktop, None, None, 0, 0x10000000, None)
    try:
        ipcs = {}
        for name, os_name in PEERS:
            p, data = fake_pair.start(net, name, os_name, True)
            procs.append(p)
            ipcs[name] = fake_pair.addr(data, p)
            hostctl = fake_pair.read_addr(data / "hostctl.addr")
            fake_pair.act_as_stream_process(proxy, hostctl, name, os_name, displays=2 if os_name == "mac" else 1)
            if os_name == "mac":
                proxy.call(hostctl, fake_pair.HOST + "ReportPermissions", {v: True for v in fake_pair.PERMS.values()})
        logs = {}
        for role, ipc, args in [(f"{n}的后台模式", ipcs[n], " --agent") for n, _ in PEERS[1:]] + [("主界面", ipcs[PEERS[0][0]], "")]:
            tmp = logs[role] = Path(tempfile.mkdtemp(dir=d))
            # 当前目录里有 portable.dat 时设置、证书都存在那里（moonlight 的 main.cpp）：不读也不写用户自己的
            (tmp / "portable.dat").touch()
            os.chdir(tmp)
            env = dict(environment(), MERIDIANDESK_IPC=ipc, MERIDIANDESK_FAKE_STREAM="1", TEMP=str(tmp), TMP=str(tmp))
            apps.append(launch(APP, desktop, env, args))
        os.chdir(ROOT)
        smoke = Smoke(desktop, apps[-1].pid, d, shots)

        def on_desktop():
            u.SetThreadDpiAwarenessContext(C.c_void_p(-4))  # 按真实像素量和存图；不设的话系统给的是缩过的坐标，图也只有左上一块
            u.SetThreadDesktop(desk)  # 只能给没有窗口的线程用，所以单开一个
            smoke.run()
        t = threading.Thread(target=on_desktop)
        t.start()
        t.join(240)
        smoke.expect(not t.is_alive(), "没卡住")
        for role, tmp in logs.items():
            text = "\n".join(f.read_text(encoding="utf-8", errors="replace") for f in tmp.glob("*.log"))
            wrong = [x for x in text.splitlines() if ".qml" in x and ("Error" in x or "Unable" in x or "loop" in x)]
            smoke.expect(not wrong, f"{role}日志里没有界面报错" + "".join("\n     " + x for x in wrong[:12]))
            if smoke.bad:  # 没过时留下程序自己说了什么（主界面那份里也有画面进程的）
                print("\n".join(x[:300] for x in text.splitlines() if ("meridiandesk" in x or "Warn" in x or "Crit" in x) and "setGeometry" not in x and "NavItem" not in x)[-6000:])
        bad = smoke.bad
    finally:
        screens = family(apps[-1].pid)[1:] if len(apps) == len(PEERS) else []
        for a in apps:
            k.TerminateProcess(a.process, 1)
            k.WaitForSingleObject(a.process, 5000)
        for lock in d.glob("*/meridiandesk-agent.lock"):  # 主界面会自己拉一个后台模式（ensureAgentRunning），锁文件第一行是它的进程号
            try:
                os.kill(int(lock.read_text().split()[0]), signal.SIGTERM)
            except (OSError, ValueError, IndexError):
                pass  # 上面已经结束的那个
        for pid in screens:  # 主程序没了它们自己会退；卡住的在这里收掉
            try:
                os.kill(pid, signal.SIGTERM)
            except OSError:
                pass
        for p in procs:
            p.kill()
            p.wait(5)
        net.close()
        u.CloseDesktop(desk)
        time.sleep(0.3)
        try:
            work.cleanup()
        except OSError as e:
            print("临时目录没清干净：", e)
    print("FAILED" if bad else "PASS")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
