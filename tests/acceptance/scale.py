"""验收驱动的补充：远程调被控电脑的显示缩放（R-044，用例在 test_display_scale.py）。

driver.py、live.py 已锁定，不改它们，在外面包一层：
- ScaleFleet 是会看缩放的 Fleet：记下控制端 Connect 流里带来的对方显示器（ConnectUpdate.grant.displays、.displays），
  主界面的显示器面板就是照它画的；
- Screens 扮演被控端推流进程里管缩放的那一半：报每块屏幕现在用哪一档、推荐哪一档、能选哪些，收到指令就改、改完回报。
"""
from __future__ import annotations

import threading
from dataclasses import dataclass

import live
from driver import Computer, Fleet, Session

WIN_STEPS = ["100%", "125%", "150%", "175%", "200%", "225%", "250%", "300%"]


def step(text: str) -> dict:
    """一档缩放的写法换成协议里的 DisplayScale：Windows 写“150%”，Mac 写“1440×900”（看起来像多大）。"""
    if text.endswith("%"):
        return {"percent": int(text[:-1])}
    w, h = text.split("×")
    return {"looks_like_width": int(w), "looks_like_height": int(h)}


def text(scale: dict | None) -> str:
    """step 反过来；对方没报（读不出是哪一档）时为空。"""
    if not scale:
        return ""
    return f"{scale['percent']}%" if scale.get("percent") else f"{scale['looks_like_width']}×{scale['looks_like_height']}"


@dataclass
class ScaleRow:
    """显示器面板里一块屏幕的「显示缩放」：现在的一档、标“推荐”的一档、能选的各档。"""
    now: str
    recommended: str
    steps: list[str]


class ScaleProxy(live.Proxy):
    """testproxy 客户端，另外记下每次会话里对方最新的显示器清单（整份替换，和主界面一样）。"""

    def __init__(self):
        self.screens: dict[str, list[dict]] = {}  # 会话编号 → 对方的显示器
        self.changed = threading.Condition()
        super().__init__()

    def watch(self, target, method, body, on_msg, on_end=lambda err: None):
        if method != live.IPC + "Connect":
            return super().watch(target, method, body, on_msg, on_end)

        def seen(m):
            update = m.get("grant") or m.get("displays")
            if update:
                with self.changed:
                    self.screens[m["request_id"]] = update.get("displays") or []
                    self.changed.notify_all()
            on_msg(m)
        return super().watch(target, method, body, seen, on_end)


class Screens:
    """被控电脑的屏幕，推流进程那一边看到的。rows：显示器编号 → 现在、推荐、能选的档。"""

    def __init__(self, computer: Computer, rows: dict[int, ScaleRow]):
        self.live, self.rows = computer.live, rows
        self.asked: list[tuple[int, str]] = []  # 收到过的指令：（显示器编号，要改成哪一档）
        self.refuse = False  # 系统不接受：什么都没改，回 SCALE_FAILED
        base = self.live.display_list  # 推流进程重启以后再报时也带上缩放，所以换掉这个方法，不只报一次
        self.live.display_list = lambda: [dict(d, **self._fields(d["index"])) for d in base()]
        self.live.proxy.watch(self.live.hostctl, live.HOST + "Commands", {}, self._on_command)
        self.report()

    def _fields(self, index: int) -> dict:
        r = self.rows[index]
        return {"scale": step(r.now), "recommended_scale": step(r.recommended), "scale_steps": [step(s) for s in r.steps]}

    def report(self):
        self.live.proxy.call(self.live.hostctl, live.HOST + "ReportDisplays", {"displays": self.live.display_list()})

    def user_sets(self, index: int, to: str):
        """电脑前的人自己在系统设置里改了缩放：推流进程发现以后重新报一遍。"""
        self.rows[index].now = to
        self.report()

    def _on_command(self, m):
        c = m.get("set_display_scale")
        if not c:
            return  # 踢人、切换显示器由 live.Live 扮演的那一半管
        index, to = c["display_index"], text(c["scale"])
        self.asked.append((index, to))
        if not self.refuse:
            self.rows[index].now = to
        display = next(d for d in self.live.display_list() if d["index"] == index)
        # 这里是 testproxy 的读线程，不能同步等回复（回复也要它读）
        self.live.proxy.watch(self.live.hostctl, live.HOST + "DisplayScaleFinished", {
            "request_id": c["request_id"], "code": "SCALE_FAILED" if self.refuse else "", "display": display}, lambda _: None)


class ScaleFleet(Fleet):
    """会看缩放的 Fleet：控制端的动作多两个（读面板、点一档）。"""

    def _ensure_net(self):
        if self._net is None:
            live.build()
            self._net, self._proxy = live.FakeNet(), ScaleProxy()

    def scale_panel(self, session: Session, until=lambda rows: True) -> dict[int, ScaleRow]:
        """控制端显示器面板此刻列出的缩放，按显示器编号。until：等面板变成这样，最多 3 秒（R-044 的验收标准）；
        等不到就返回最后的样子，由用例断言。"""
        def rows():
            return {d["index"]: ScaleRow(text(d.get("scale")), text(d.get("recommended_scale")),
                                         [text(s) for s in d.get("scale_steps") or []])
                    for d in self._proxy.screens.get(session._attempt._rid, [])}
        with self._proxy.changed:
            self._proxy.changed.wait_for(lambda: until(rows()), timeout=3)
            return rows()

    def set_scale(self, session: Session, index: int, to: str) -> str:
        """在面板里给这块屏幕点一档，返回界面上的提示；改成了为空。"""
        a = session._attempt
        r = a._mine.proxy.call(a._mine.ipc, live.IPC + "SetDisplayScale",
                               {"request_id": a._rid, "display_index": index, "scale": step(to)})
        return live.code_text(r["code"], r.get("detail", "")) if r.get("code") else ""
