"""内置 VNC 查看器的冒烟（R-010、D-12，K-08b）：真主界面 + 假组网 + 假 Mac 屏幕共享，从检查器点“用兜底远程桌面连接”走到键鼠到达。

  python -X utf8 tools/dev/vnc_smoke.py

要先编好主界面（tools/build/moonlight.cmd）。只在 Windows 上跑（查看器只在 Win 版里）。步骤和断言：
1. fake_pair.py --fallback 起假组网和工作室 iMac（开了兜底，配本机 5901 的 tools/dev/fake_vnc.py）；主界面设 MERIDIANDESK_VNC_ADDR 连它。
2. 点工作室 iMac → “···” → “用兜底远程桌面连接”：弹出“工作室 iMac 的屏幕”窗口。
3. 错的密码：假屏幕共享解出账号、判失败；窗口写“账号或密码不对”。（同时证明 ARD 认证的 DH + AES 两边对得上）
4. 对的密码：认证通过，客户端申请的编码里有 ZRLE（16，靠 Qt 的 zlib）。
5. 键鼠（要屏幕没锁、窗口能到前台，否则这一步记“跳过”）：Ctrl+C 到对方是 Command（Super_L 65515）+ c，Shift+1 是 “!”，
   Tab 是 65289，点窗口中间是左键（掩码 1），滚轮下是掩码 16。
6. 关窗：假屏幕共享看到断开。
退出码 0 = 全部通过（键鼠跳过也算通过，会打印出来），1 = 有一步不对。
"""
from __future__ import annotations

import json
import os
import queue
import subprocess
import sys
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
EXE = ROOT / "build/mlq/app/release/Moonlight.exe"
UIA = ROOT / "tools/dev/uia.ps1"
TITLE = "工作室 iMac 的屏幕"
QT_BIN = r"C:\Qt\6.11.3\msvc2022_64\bin"


def uia(*args: str) -> subprocess.CompletedProcess:
    r = subprocess.run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(UIA), *args],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if os.environ.get("VNC_SMOKE_DEBUG"):
        print(f"    uia {args[0]} {args[-1]} → {r.returncode} {r.stdout.strip()[:300]} {r.stderr.strip()[:300]}", flush=True)
    return r


class Events:
    """fake_pair 的标准输出：前几行是地址，之后混着假屏幕共享打印的 JSON 事件。"""

    def __init__(self, stream):
        self.q: queue.Queue[str] = queue.Queue()
        self.lines: list[str] = []
        threading.Thread(target=self._pump, args=(stream,), daemon=True).start()

    def _pump(self, stream):
        for line in stream:
            self.q.put(line.rstrip("\n"))

    def wait(self, pred, timeout: float = 10) -> str | None:
        """等一行满足 pred（之前读到的也算）。"""
        for line in self.lines:
            if pred(line):
                return line
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            try:
                line = self.q.get(timeout=0.1)
            except queue.Empty:
                continue
            self.lines.append(line)
            if pred(line):
                return line
        return None

    def json_since(self, start: int) -> list[dict]:
        self.wait(lambda _: False, 0.5)  # 把队列里的都收进来
        out = []
        for line in self.lines[start:]:
            if line.startswith("{"):
                try:
                    out.append(json.loads(line))
                except json.JSONDecodeError:
                    pass
        return out


def wait_for(fn, timeout: float = 15) -> bool:
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if fn():
            return True
        time.sleep(0.3)
    return False


def main() -> int:
    if not EXE.exists():
        print(f"没有 {EXE}，先运行 tools\\build\\moonlight.cmd")
        return 1
    pair = subprocess.Popen([sys.executable, "-X", "utf8", str(ROOT / "tools/dev/fake_pair.py"), "--fallback"],
                            stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, encoding="utf-8", errors="replace")
    ev = Events(pair.stdout)
    ui = None
    fails: list[str] = []

    def check(ok: bool, what: str):
        print(("通过  " if ok else "不对  ") + what, flush=True)
        if not ok:
            fails.append(what)

    try:
        line = ev.wait(lambda l: l.startswith("控制端"), 120)
        if not line or not ev.wait(lambda l: l.startswith("跑着呢"), 120):
            print("假组网没起来：\n" + "\n".join(ev.lines))
            return 1
        ipc = line.split("MERIDIANDESK_IPC=")[1].split()[0]
        env = dict(os.environ, MERIDIANDESK_IPC=ipc, MERIDIANDESK_VNC_ADDR="127.0.0.1:5901", PATH=QT_BIN + os.pathsep + os.environ["PATH"])
        ui = subprocess.Popen([str(EXE)], cwd=EXE.parent, env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        pid = str(ui.pid)

        check(wait_for(lambda: uia("invoke", "-ProcId", pid, "-Name", "工作室 iMac*").returncode == 0, 30), "列表里点到工作室 iMac")
        time.sleep(1)
        # 照原型，“用兜底远程桌面连接”在检查器“···”（更多操作）菜单里（K-13）
        check(uia("invoke", "-ProcId", pid, "-Name", "更多操作").returncode == 0, "点“···”打开更多操作")
        time.sleep(1)
        check(uia("invoke", "-ProcId", pid, "-Name", "用兜底远程桌面连接").returncode == 0, "点“用兜底远程桌面连接”")
        check(wait_for(lambda: "账号（用户名）" in uia("names", "-ProcId", pid, "-Title", TITLE).stdout), "弹出查看器窗口，有账号框")
        names = uia("names", "-ProcId", pid, "-Title", TITLE).stdout
        check("Edit\t密码" in names or "Group\t密码" in names, "密码框读屏念得出“密码”（框自己的名字，或外框组名）")

        # 错的密码
        uia("fill", "-ProcId", pid, "-Title", TITLE, "-Index", "0", "-Value", "dev")
        uia("fill", "-ProcId", pid, "-Title", TITLE, "-Index", "1", "-Value", "wrong")
        uia("invoke", "-ProcId", pid, "-Title", TITLE, "-Name", "连接")
        check(ev.wait(lambda l: '"auth": "failed"' in l and '"user": "dev"' in l) is not None, "错密码：假屏幕共享解出账号 dev、判失败（ARD 加密两边对得上）")
        check(wait_for(lambda: "账号或密码不对" in uia("names", "-ProcId", pid, "-Title", TITLE).stdout, 10), "窗口写“账号或密码不对”")

        # 对的密码
        uia("fill", "-ProcId", pid, "-Title", TITLE, "-Index", "1", "-Value", "dev-pass")
        uia("invoke", "-ProcId", pid, "-Title", TITLE, "-Name", "连接")
        check(ev.wait(lambda l: '"auth": "ok"' in l) is not None, "对的密码：认证通过")
        enc = ev.wait(lambda l: l.startswith('{"encodings"'))
        check(enc is not None and 16 in json.loads(enc)["encodings"], "申请的编码里有 ZRLE（16）")
        time.sleep(1)

        # 键鼠
        mark = len(ev.lines)
        k = uia("keys", "-ProcId", pid, "-Title", TITLE)
        if k.returncode == 2:
            print("跳过  键鼠：窗口到不了前台（屏幕锁着？）", flush=True)
        else:
            time.sleep(1)
            got = ev.json_since(mark)
            keys = [(e["key"], e["down"]) for e in got if "key" in e]
            check(keys[:4] == [(0xffeb, True), (ord("c"), True), (ord("c"), False), (0xffeb, False)], f"Ctrl+C → Command + c（收到 {keys[:4]}）")
            check((ord("!"), True) in keys, "Shift+1 → “!”")
            check((0xff09, True) in keys, "Tab 发给对方")
            masks = [e["buttons"] for e in got if "buttons" in e]
            check(1 in masks, "点窗口中间 → 左键（掩码 1）")
            check(16 in masks, "滚轮下 → 掩码 16")

        uia("close", "-ProcId", pid, "-Title", TITLE)
        check(ev.wait(lambda l: '"closed": true' in l) is not None, "关窗后假屏幕共享看到断开")
    finally:
        if ui:
            ui.kill()
        try:
            pair.stdin.write("quit\n")
            pair.stdin.flush()
            pair.wait(10)
        except (OSError, subprocess.TimeoutExpired):
            pair.kill()
    if fails and os.environ.get("VNC_SMOKE_DEBUG"):
        print("fake_pair 输出：\n" + "\n".join(ev.lines[-40:]))
    print("全部通过" if not fails else f"{len(fails)} 步不对", flush=True)
    return 1 if fails else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
