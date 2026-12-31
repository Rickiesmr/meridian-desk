"""真的主界面上看“控制中”“被控制中”（bugfix.md 2026-12-30）：两台真实组网服务（假组网），各真的走一次控制。

先从这台控制 MacBook Pro：那一行和检查器写“控制中”；断开后变回来。再让 MacBook Pro 控制这台：本机那行写“正在被 … 控制”，侧栏写“被控中”（读屏读不到那行字，看截图）。
每种状态隔一会儿截两张，两张不一样说明大图上的光在动。场面和 control_center_smoke.py 共用，也全在看不见的桌面上。
先编过主界面（tools/build/moonlight.cmd）。用法：python tools/dev/activity_smoke.py <存截图的文件夹>。退出码 0 = 全过。
"""
from __future__ import annotations

import sys
import time

import control_center_smoke as cc
import fake_pair

IPCS: dict[str, str] = {}
addr = fake_pair.addr


def remember(d, p):
    """记下两台的本机接口地址，按启动先后：这台、MacBook Pro。"""
    a = addr(d, p)
    IPCS["self" if not IPCS else "mac"] = a
    return a


class Activity(cc.Smoke):
    def says(self, want: str, seconds: float = 10) -> bool:
        return bool(cc.until(lambda: want in self.uia("names", title="Meridian Desk"), seconds))

    def pair(self, name: str) -> None:
        """隔 1.7 秒截两张主窗口。"""
        time.sleep(1.5)
        self.shot("Meridian Desk", name + "-a")
        time.sleep(1.7)
        self.shot("Meridian Desk", name + "-b")
        if self.shots:
            a, b = ((self.shots / f"{name}-{x}.png").read_bytes() for x in "ab")
            self.expect(a != b, f"{name}：大图上的光在动")

    def run(self) -> None:
        if not self.expect(self.window("Meridian Desk", 15), "主窗口打开"):
            return
        time.sleep(2)
        self.click("MacBook Pro*")
        time.sleep(0.5)
        self.click("连接")
        self.expect(self.window("MacBook Pro（开发用替身画面）", 15), "连上，出画面")
        self.click("再连一台电脑")  # 出画面后设备列表收着（specs/006）
        self.expect(self.window("Meridian Desk"), "设备列表回来")
        self.expect(self.says("MacBook Pro，控制中"), "正在控制的那行写“控制中”")
        self.pair("控制中")
        self.click("控制中心", "断开")
        self.expect(self.gone("MacBook Pro（开发用替身画面）", 8), "断开")
        self.expect(cc.until(lambda: "控制中" not in self.uia("names", title="Meridian Desk"), 10), "断开后不再写“控制中”")

        self.click("书房电脑*")
        proxy = fake_pair.Proxy()
        fake_pair.ask(proxy, IPCS["mac"], "书房电脑")
        self.expect(self.says("（MacBook Pro）控制"), "本机那行写正在被谁、从哪台电脑控制")
        self.pair("被控制中")
        self.click("MacBook Pro*")
        self.expect(self.says("MacBook Pro，正在控制这台电脑"), "正在控制本机的那行写明，不能反过来连（说明文字读屏读不到，看截图）")
        time.sleep(1)
        self.shot("Meridian Desk", "不能反过来控制")


if __name__ == "__main__":
    fake_pair.addr, cc.Smoke = remember, Activity
    sys.exit(cc.main())
