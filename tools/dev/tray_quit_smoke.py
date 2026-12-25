"""Windows 托盘右键「退出」真的退得掉（F-0151，2026-12-25 用户：“win无法右键退出”）。

真的后台模式（Moonlight.exe --agent）+ 假组网两台电脑。两种情形各走一遍：没人远程、正被远程控制（提示条、防窥画面、发送浮窗开着，
这些窗口不许关，会把 Qt 的 quit() 顶回去）。照用户的点法：右键菜单选「退出」，确认框点「是」，看进程退没退。
后台模式跑在单独建的、看不见的桌面上：当前用户的屏幕上不出现任何东西，也不往用户的窗口发消息。
先编过主界面（tools/build/moonlight.cmd）。用法：tray_quit_smoke.py [--exe 路径]。退出码 0 = 两种情形都退掉了。
"""
import argparse
import ctypes as C
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
import uuid
from ctypes import wintypes as W
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "acceptance"))
from fakenet import FakeNet  # noqa: E402
from live import BIN, EXE, HOST, IPC, Proxy, build  # noqa: E402

u, k = C.WinDLL("user32", use_last_error=True), C.WinDLL("kernel32", use_last_error=True)
u.CreateDesktopW.restype = W.HANDLE
u.CreateDesktopW.argtypes = [W.LPCWSTR, C.c_void_p, C.c_void_p, W.DWORD, W.DWORD, C.c_void_p]
u.SetThreadDesktop.argtypes = u.CloseDesktop.argtypes = [W.HANDLE]
u.FindWindowW.restype = W.HWND
u.FindWindowW.argtypes = [W.LPCWSTR, W.LPCWSTR]
u.PostMessageW.argtypes = [W.HWND, W.UINT, W.WPARAM, W.LPARAM]
k.TerminateProcess.argtypes = [W.HANDLE, W.UINT]
k.WaitForSingleObject.argtypes = [W.HANDLE, W.DWORD]
WM_KEYDOWN, WM_COMMAND, WM_CONTEXTMENU, WM_TRAY = 0x100, 0x111, 0x7B, 0x8001
VK_RETURN, VK_DOWN, IDYES = 0x0D, 0x28, 6


class STARTUPINFO(C.Structure):
    _fields_ = [("cb", W.DWORD), ("r1", W.LPWSTR), ("lpDesktop", W.LPWSTR), ("title", W.LPWSTR), *[(n, W.DWORD) for n in "abcdefgh"],
                ("show", W.WORD), ("cb2", W.WORD), ("r2", C.c_void_p), ("i", W.HANDLE), ("o", W.HANDLE), ("e", W.HANDLE)]


class PROCESSINFO(C.Structure):
    _fields_ = [("process", W.HANDLE), ("thread", W.HANDLE), ("pid", W.DWORD), ("tid", W.DWORD)]


def launch(exe: Path, desktop: str, env: dict, args: str) -> PROCESSINFO:
    """subprocess 不能指定桌面，所以自己调 CreateProcess"""
    si, pi = STARTUPINFO(lpDesktop="WinSta0\\" + desktop), PROCESSINFO()
    si.cb = C.sizeof(si)
    block = C.create_unicode_buffer("".join(f"{a}={b}\0" for a, b in env.items()) + "\0")
    if not k.CreateProcessW(str(exe), C.create_unicode_buffer(f'"{exe}"{args}'), None, None, False, 0x400 | 0x08000000, block, None,
                            C.byref(si), C.byref(pi)):
        raise C.WinError(C.get_last_error())
    return pi


def until(f, seconds: float):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if v := f():
            return v
        time.sleep(0.05)
    return None


def click_quit(desk, out: dict) -> None:
    """在那张桌面上照用户的点法走一遍。单开线程：SetThreadDesktop 只能给没有窗口的线程用。"""
    if not u.SetThreadDesktop(desk):
        out["error"] = f"SetThreadDesktop {C.get_last_error()}"
        return
    tray = until(lambda: u.FindWindowW("MeridianDeskTray", None), 10)
    if not tray:
        out["error"] = "没有托盘窗口"
        return
    u.PostMessageW(tray, WM_TRAY, (300 << 16) | 300, (1 << 16) | WM_CONTEXTMENU)
    if not until(lambda: u.FindWindowW("#32768", None), 5):
        out["error"] = "右键菜单没出来"
        return
    for key in (VK_DOWN, VK_DOWN, VK_DOWN, VK_RETURN):  # 打开、重启、退出
        u.PostMessageW(tray, WM_KEYDOWN, key, 0)
        time.sleep(0.1)
    box = until(lambda: u.FindWindowW("#32770", "Meridian Desk"), 5)
    if not box:
        out["error"] = "确认框没出来"
        return
    time.sleep(0.3)
    u.PostMessageW(box, WM_COMMAND, IDYES, 0)
    out["confirmed"] = True


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--exe", type=Path, default=ROOT / "build/mlq/app/release/Moonlight.exe")
    exe = ap.parse_args().exe.resolve()
    build()
    net, proxy, procs, bad = FakeNet(), Proxy(), [], 0
    name = "md-tray-" + uuid.uuid4().hex[:8]
    desk = u.CreateDesktopW(name, None, None, 0, 0x10000000, None)
    if not desk:
        raise C.WinError(C.get_last_error())

    def service(node_name: str, os_name: str):
        node = net.add(node_name, "alice", os_name, logged_in=True)
        d = Path(tempfile.mkdtemp(prefix="meridiandesk-tray-"))
        (d / "settings.json").write_text(json.dumps({"schema_version": 1, "allow_control": True}))
        env = dict(os.environ, MERIDIANDESK_DATA_DIR=str(d), MERIDIANDESK_FAKENET=net.base, MERIDIANDESK_FAKENET_TOKEN=node.token,
                   MERIDIANDESK_INSTALL_ID=str(uuid.uuid4()), MERIDIANDESK_FAKE_OS=os_name)
        procs.append(subprocess.Popen([str(BIN / ("meridiandesk-svc" + EXE))], env=env, stdout=open(d / "svc.txt", "w", encoding="utf-8"),
                                      stderr=subprocess.STDOUT, creationflags=0x08000000))
        assert until((d / "hostctl.addr").exists, 15), "组网服务没起来"
        time.sleep(0.2)
        return (d / "ipc.addr").read_text().strip(), (d / "hostctl.addr").read_text().strip(), d

    try:
        ctl_ipc, _, _ = service("书房电脑", "mac")
        host_ipc, hostctl, host_dir = service("客厅电脑", "win")
        proxy.watch(hostctl, HOST + "Commands", {}, lambda m: m.get("kick_client_cert_sha256") and proxy.watch(
            hostctl, HOST + "Kicked", {"client_cert_sha256": m["kick_client_cert_sha256"]}, lambda _: None))
        devs, events = {}, []
        proxy.watch(ctl_ipc, IPC + "WatchDevices", {}, devs.update)
        for case in ("没人远程", "正被远程控制"):
            tmp = Path(tempfile.mkdtemp(prefix="meridiandesk-tray-agent-"))  # 单实例锁和日志都在临时目录里，不碰用户的
            env = dict(os.environ, MERIDIANDESK_IPC=host_ipc, TEMP=str(tmp), TMP=str(tmp), PATH=r"C:\Qt\6.11.3\msvc2022_64\bin;" + os.environ["PATH"])
            pi = launch(exe, name, env, " --agent")
            main_window = launch(exe, name, env, "")  # 退出要连主窗口一起关
            try:
                time.sleep(4)
                if case != "没人远程":
                    dev = until(lambda: next((d["id"] for d in devs.get("devices", []) if d["name"] == "客厅电脑" and d.get("can_connect")), None), 15)
                    proxy.watch(ctl_ipc, IPC + "Connect", {"device_id": dev, "stream_client_cert_sha256": "ab" * 32}, events.append)
                    if not until(lambda: any(m.get("grant") for m in events), 10):
                        print(case, "：会话没建起来", events)
                        bad += 1
                        continue
                    time.sleep(1)
                out = {}
                t = threading.Thread(target=click_quit, args=(desk, out))
                t.start()
                t.join(40)
                gone = k.WaitForSingleObject(pi.process, 5000) == 0
                print(f"{case}：{out}，5 秒内{'退掉了' if gone else '没退掉'}")
                window_gone = k.WaitForSingleObject(main_window.process, 3000) == 0
                print(f"   主窗口{'也关了' if window_gone else '没关掉'}")
                bad += not (gone and window_gone and out.get("confirmed"))
            finally:
                k.TerminateProcess(pi.process, 1)
                k.TerminateProcess(main_window.process, 1)
                for f in tmp.glob("*.log"):
                    print("   " + "\n   ".join(x for x in f.read_text(encoding="utf-8", errors="replace").splitlines() if "meridiandesk:" in x))
    finally:
        for p in procs:
            p.kill()
        u.CloseDesktop(desk)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
