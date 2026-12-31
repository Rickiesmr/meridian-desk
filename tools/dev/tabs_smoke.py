"""T-R601-3、T-R602-1、T-R603-1、T-R606-1、T-R606-2、T-R608-1：真的主界面同时控制两台，在标签之间换（specs/006-多设备标签页/spec.md）。

三台真实组网服务（假组网），画面用开发用替身窗口，每台一个真的画面进程。场面和 control_center_smoke.py 共用，也全在看不见的桌面上。
先编过主界面（tools/build/moonlight.cmd）。用法：python tools/dev/tabs_smoke.py [存截图的文件夹 | --quit | --far]。--quit 只查控制着两台时从托盘退出，
--far 查线路慢时的断开、取消，和全屏着换标签、还在等时关掉设备列表。退出码 0 = 全过。
"""
from __future__ import annotations

import hashlib
import sys
import threading
import time

import control_center_smoke as cc
import fake_pair
import fakenet
from control_center_smoke import family, k, rect, u, until, windows

A, B = "MacBook Pro", "客厅电脑"
IPCS: list[str] = []
addr = fake_pair.addr


def remember(d, p):
    """记下每台的本机接口地址，按 cc.PEERS 的先后。"""
    IPCS.append(addr(d, p))
    return IPCS[-1]


def screen(name: str) -> str:
    """替身画面的窗口标题。"""
    return f"{name}（开发用替身画面）"


class Tabs(cc.Smoke):
    def seen(self) -> list[str]:
        """看得见的画面窗口。"""
        return [t for t in windows(self.pid) if "替身画面" in t]

    def connect(self, name: str) -> None:
        self.click(name + "*")
        time.sleep(0.4)
        at = time.monotonic()
        self.click("连接")
        self.expect(self.window(screen(name), 15), f"{name} 出画面（点按钮起 {time.monotonic() - at:.1f} 秒，含 1 秒多起 PowerShell）")

    def switch(self, to: str, what: str) -> None:
        """点 to 的标签；一直盯着窗口，看切换那一下有没有露出桌面、花了多久。"""
        old = self.seen()[0]
        before, log, stop = rect(windows(self.pid)[old]), [], threading.Event()

        def look():
            u.SetThreadDesktop(self.desk)
            while not stop.is_set():
                log.append((time.monotonic(), tuple(self.seen())))
                time.sleep(0.004)
        t = threading.Thread(target=look)
        t.start()
        self.click(to)
        time.sleep(0.8)
        stop.set()
        t.join()
        changed = [i for i, (_, s) in enumerate(log) if s != (old,)]
        done = next((i for i, (_, s) in enumerate(log) if s == (screen(to),)), None)
        self.expect(done is not None and self.seen() == [screen(to)], what + f"：只看得见它（{self.seen()}）")
        self.expect(all(s for _, s in log), "切换中间没有露出桌面")
        if done is not None:
            took = log[done][0] - log[changed[0]][0]
            self.expect(took < 0.5, f"两个窗口交接用了 {took * 1000:.0f} 毫秒")
            self.expect(rect(windows(self.pid)[screen(to)]) == before, "窗口的位置和大小没变")

    def tabs(self) -> str:
        """现在读得到的按钮。"""
        return self.uia("names")

    def run(self) -> None:
        self.desk = u.GetThreadDesktop(k.GetCurrentThreadId())
        main = self.window("Meridian Desk", 15)
        if not self.expect(main, "主窗口打开"):
            return
        time.sleep(2)
        base = len(family(self.pid))
        self.connect(A)
        self.expect(self.gone("Meridian Desk"), "设备列表收起来")
        self.expect(self.window("标签页"), "只有一台时标题栏上也有标签条")
        h = windows(self.pid)[screen(A)]
        u.SetWindowPos(h, None, 140, 90, 1180, 720, 0x14)
        time.sleep(0.5)

        self.click("再连一台电脑")
        self.expect(self.window("Meridian Desk"), "点加号，设备列表回来")
        self.expect(self.seen() == [screen(A)], "第一台的画面还在")
        self.click(A + "*")
        self.expect("切到画面" in self.tabs(), "正在控制的那台显示「切到画面」")
        self.shot("Meridian Desk", "1-设备列表")
        self.connect(B)
        self.expect(until(lambda: self.seen() == [screen(B)], 3) and self.gone("Meridian Desk"), "第二台占了同一个窗口，第一台和设备列表都收起来")
        self.expect(len(family(self.pid)) == base + 2, "每台一个画面进程")
        self.expect(rect(windows(self.pid)[screen(B)]) == rect(h), "和第一台的窗口位置、大小一样")
        self.shot("标签页", "2-标签条")
        self.shot(screen(B), "2-第二台")

        self.switch(A, "点第一台的标签")
        self.switch(B, "再点回第二台")
        self.switch(A, "再点第一台")

        u.ShowWindow(cc.W.HWND(windows(self.pid)[screen(A)]), 3)
        time.sleep(0.6)
        self.switch(B, "最大化着换")
        self.expect(u.IsZoomed(cc.W.HWND(windows(self.pid)[screen(B)])), "换过来也是最大化的")
        u.ShowWindow(cc.W.HWND(windows(self.pid)[screen(B)]), 9)
        time.sleep(0.4)
        self.switch(A, "还原后再换")

        self.click("控制中心", "断开")
        self.expect(until(lambda: self.seen() == [screen(B)], 6), "断开当前这台，自动换到另一台")
        self.expect(until(lambda: len(family(self.pid)) == base + 1, 6), "它的画面进程退出了")
        self.expect(A not in self.tabs(), "标签条上没有它了")

        self.click("再连一台电脑")
        self.window("Meridian Desk")
        self.connect(A)
        self.click("关闭 " + A)
        self.expect(until(lambda: self.seen() == [screen(B)], 6), "点标签上的关闭，回到另一台")

        self.click("再连一台电脑")
        self.window("Meridian Desk")
        self.connect(A)
        fake_pair.Proxy().call(IPCS[2], fake_pair.IPC + "EndHostedSession", {})
        told = self.window("提示", 5) and self.tabs()
        self.expect(told and f"和{B}的连接已结束" in told, "没在看的那台被对方断开：当前画面上有提示")
        self.shot("提示", "3-提示")
        self.expect(until(lambda: "关闭 " + B not in self.tabs(), 10) and self.seen() == [screen(A)], "它的标签消失，当前画面不动")
        self.click("控制中心", "断开")
        self.expect(until(lambda: not self.seen(), 6) and self.window("Meridian Desk"), "最后一台断开，回到设备列表")

        self.connect(A)
        self.click("再连一台电脑")
        self.window("Meridian Desk")
        self.connect(B)
        self.click("控制中心", "断开全部*")
        self.expect(until(lambda: not self.seen(), 6) and self.window("Meridian Desk"), "断开全部，回到设备列表")
        self.expect(until(lambda: len(family(self.pid)) == base, 6), "画面进程都退出了")

        self.connect(A)
        self.click("再连一台电脑")
        self.window("Meridian Desk")
        self.connect(B)
        self.ends(family(self.pid)[base:], lambda: k.TerminateProcess(k.OpenProcess(1, False, self.pid), 1), "主程序被强行结束")

    def ends(self, kids: list[int], stop, what: str) -> None:
        """stop 让主程序没了：画面进程都要退，被控的两台都要知道。"""
        ended, proxy = [threading.Event(), threading.Event()], fake_pair.Proxy()
        for i, e in enumerate(ended):
            proxy.watch(IPCS[i + 1], fake_pair.IPC + "WatchHost", {}, lambda m, e=e: e.set() if "hide_banner_reason" in m else None)
        time.sleep(1)
        stop()
        self.expect(until(lambda: not alive(self.pid), 5), what + "：主程序退了")
        self.expect(until(lambda: not any(alive(p) for p in kids), 8), "画面进程自己都退了")
        self.expect(all(e.wait(8) for e in ended), "被控的两台都知道会话结束了")


class Quit(Tabs):
    """正在控制两台、设备列表收着时，托盘「退出」要真的退（R-608）。"""

    def run(self) -> None:
        self.desk = u.GetThreadDesktop(k.GetCurrentThreadId())
        self.window("Meridian Desk", 15)
        time.sleep(2)
        base = len(family(self.pid))
        self.connect(A)
        self.click("再连一台电脑")
        self.window("Meridian Desk")
        self.connect(B)

        def quit_like_tray():
            """后台模式就是这样叫主窗口退出的（singlewindow.cpp quitMainWindow）；套接字名按临时目录算，不会碰到用户自己开着的。"""
            tmp = next(self.d.glob("*/meridiandesk-main.lock")).parent
            name = hashlib.sha256(tmp.as_posix().encode()).hexdigest()[:16]
            with open(rf"\\.\pipe\meridiandesk-main-{name}", "r+b", buffering=0) as pipe:
                pipe.write(b"quit\n")
                time.sleep(0.5)
        self.ends(family(self.pid)[base:], quit_like_tray, "托盘退出")


class Far(Tabs):
    """审查 006 时查出来的几处（evidence.md「审查」）：假组网没有延迟，平时测不出来。"""

    def run(self) -> None:
        self.desk = u.GetThreadDesktop(k.GetCurrentThreadId())
        self.window("Meridian Desk", 15)
        time.sleep(2)
        base, delay, serve = len(family(self.pid)), [0.0], fakenet._RouterHandler.handle

        def slow(handler):
            time.sleep(delay[0])  # 每次拨到对方都要这么久：隔着大洋、走中继时就是这样
            serve(handler)
        fakenet._RouterHandler.handle = slow
        said: list[str] = []
        fake_pair.Proxy().watch(IPCS[1], fake_pair.IPC + "WatchHost", {}, lambda m: said.extend(x for x in m if x in ("show_banner", "hide_banner_reason")))
        time.sleep(1)

        self.connect(A)
        h = windows(self.pid)[screen(A)]
        u.SetWindowPos(h, None, 140, 90, 1180, 720, 0x14)
        time.sleep(0.5)
        self.click("再连一台电脑")
        self.window("Meridian Desk")
        self.connect(B)
        self.click("控制中心", "全屏")
        self.expect(until(lambda: u.IsZoomed(cc.W.HWND(windows(self.pid)[screen(B)])), 4), "全屏")
        time.sleep(0.5)
        self.click(A)
        self.expect(until(lambda: self.seen() == [screen(A)], 4) and u.IsZoomed(cc.W.HWND(h)), "全屏着换标签，还是全屏")
        self.click("控制中心", "退出全屏")
        self.expect(until(lambda: not u.IsZoomed(cc.W.HWND(h)), 4), "退出全屏，变回窗口")
        time.sleep(0.5)
        self.expect(rect(h) == (140, 90, 1320, 810), f"窗口回到全屏以前的位置和大小（{rect(h)}）")
        self.click("控制中心", "断开全部*")
        self.expect(until(lambda: len(family(self.pid)) == base, 10) and self.window("Meridian Desk"), "断开全部")

        self.connect(A)
        delay[0] = 0.6
        said.clear()
        self.click("控制中心", "断开")
        self.expect(until(lambda: "hide_banner_reason" in said, 6), "线路慢时点断开，对方也马上知道")
        self.expect(until(lambda: len(family(self.pid)) == base, 6), "说完了画面进程才退")

        delay[0] = 4
        said.clear()
        self.click("连接")  # 刚点完按钮有一小段不收点击，分两次点
        self.click("取消连接")
        time.sleep(8)
        self.expect(not said or said[-1] == "hide_banner_reason", f"请求还在路上就取消：对方那边没留下会话（{said}）")
        self.expect(until(lambda: len(family(self.pid)) == base, 6), "画面进程退了")

        self.click("连接")
        u.PostMessageW(cc.W.HWND(windows(self.pid)["Meridian Desk"]), 0x10, 0, 0)
        self.expect(until(lambda: not alive(self.pid), 6), "还在等的时候关掉设备列表：程序退了，没有藏着不走")


def alive(pid: int) -> bool:
    """这个进程还在。"""
    h = k.OpenProcess(0x100000, False, pid)
    if not h:
        return False
    there = k.WaitForSingleObject(h, 0) == 0x102
    k.CloseHandle(h)
    return there


if __name__ == "__main__":
    k.OpenProcess.restype = u.GetThreadDesktop.restype = cc.W.HANDLE
    k.TerminateProcess.argtypes, k.WaitForSingleObject.argtypes, k.CloseHandle.argtypes = [cc.W.HANDLE, cc.W.UINT], [cc.W.HANDLE, cc.W.DWORD], [cc.W.HANDLE]
    cc.PEERS.append((B, "win"))
    fake_pair.addr, cc.Smoke = remember, Quit if "--quit" in sys.argv else Far if "--far" in sys.argv else Tabs
    sys.argv = [a for a in sys.argv if a not in ("--quit", "--far")]
    sys.exit(cc.main())
