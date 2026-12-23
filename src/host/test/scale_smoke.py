"""远程调缩放的冒烟测试（R-044，T-R044-3、T-R044-4 里不用真屏幕的部分）。

真的：控制端和被控端两个组网服务（测试构建、假组网）、推流进程一侧的 src/host（scale_host，和推流进程同一套工具链编）。
假的：屏幕（一个文本文件，scale_host.cpp），所以不会动到这台电脑的显示设置。
验的是：清单带缩放、推流中也跟着变（电脑前的人改、插屏幕、采不了的屏幕不占编号、拔掉一块别的编号不变）、改之前先落盘、推流断一下不改回、
会话结束改回、推流进程被杀后下次启动改回（显示器名换了也认得）、电脑前的人改过就不动、组网服务没了也改回、没有的档和屏幕被拒；
开流前正赶上采不了、会话中换了分辨率、刚改完就断开、换了别人登录、早先测试包留下的记录，这几种情况也不出错。

用法（仓库根目录）：python -X utf8 src/host/test/scale_smoke.py
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests" / "acceptance"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from scale import ScaleFleet  # noqa: E402
import live  # noqa: E402
import smoke  # noqa: E402

A, B, C = r"\\.\DISPLAY1", r"\\.\DISPLAY2", r"\\.\DISPLAY3"
POLL = 13  # 推流进程每 10 秒重列一次显示器（displays_poll），留 3 秒余量


class Host:
    """scale_host 进程和它的假屏幕。"""

    def __init__(self, hostctl: str):
        self.dir = Path(tempfile.mkdtemp(prefix="meridiandesk-scale-smoke-"))
        self.screens = self.dir / "screens.txt"
        self.record = self.dir / "display-scale.json"
        self.env = dict(os.environ, MERIDIANDESK_HOSTCTL="http://" + hostctl, FAKE_SCREENS=str(self.screens), FAKE_DATA=str(self.dir),
                        PATH=str(smoke.MSYS / "ucrt64" / "bin") + os.pathsep + os.environ["PATH"])
        self.lines: list[str] = []
        self.proc = None

    def write(self, *rows):
        self.screens.write_text("".join(" ".join(map(str, r)) + "\n" for r in rows), encoding="ascii")

    def percent(self, monitor: str) -> int:
        for line in self.screens.read_text(encoding="ascii").splitlines():
            f = line.split()
            if len(f) == 6 and f[1] == monitor:
                return int(f[2])
        return 0

    def start(self):
        self.proc = subprocess.Popen([str(smoke.OUT / "scale_host.exe")], env=self.env, stdout=subprocess.PIPE,
                                     stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")

        def read(p):
            for line in p.stdout:
                self.lines.append(line.rstrip())
        threading.Thread(target=read, args=(self.proc,), daemon=True).start()

    def kill(self):
        self.proc.kill()
        self.proc.wait(10)

    def restart(self):
        self.kill()
        reported = sum("已回报显示器" in x for x in self.lines)
        self.start()
        assert until(lambda: sum("已回报显示器" in x for x in self.lines) > reported, 10), "推流进程没起来"

    def sets(self) -> list[str]:
        return [line.removeprefix("FAKE set ") for line in self.lines if line.startswith("FAKE set ")]


def until(cond, seconds: float) -> bool:
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if cond():
            return True
        time.sleep(0.05)
    return False


def check(name: str, ok: bool, detail=""):
    print(("  通过  " if ok else "  失败  ") + name + (f"（{detail}）" if detail != "" else ""), flush=True)
    if not ok:
        raise AssertionError(name)


def run(host: Host, f: ScaleFleet, me, office):
    now = lambda s: {i: r.now for i, r in f.scale_panel(s).items()}  # noqa: E731
    listed = lambda s, want, t: until(lambda: now(s) == want, t)  # noqa: E731

    host.write([A, "mon-a", 150, 1, 3840, 2160], ["NOCAPTURE", "mon-x", 100, 0, 800, 600], [B, "mon-b", 100, 0, 1920, 1080])
    host.start()
    check("订阅上、报了显示器", until(lambda: any("已回报显示器 2 块" in x for x in host.lines), 15))
    s = me.connect(office).session
    (host.dir / "streaming").touch()
    check("清单带缩放", listed(s, {1: "150%", 2: "100%"}, 3), now(s))

    t0 = time.monotonic()
    check("改第 2 块成功", f.set_scale(s, 2, "200%") == "")
    check("3 秒内面板跟着变", listed(s, {1: "150%", 2: "200%"}, 3), f"{time.monotonic() - t0:.2f} 秒")
    check("改之前原来那档已经落盘", host.sets() == [rf"{B} 200 saved=1"], host.sets())
    check("没有的档被拒", f.set_scale(s, 2, "300%") != "" and host.percent("mon-b") == 200)
    check("没有的屏幕被拒", f.set_scale(s, 3, "200%") != "")
    check("同一次会话再改", f.set_scale(s, 2, "250%") == "")

    host.write([A, "mon-a", 125, 1, 3840, 2160], ["NOCAPTURE", "mon-x", 100, 0, 800, 600], [B, "mon-b", 250, 0, 1920, 1080],
               [C, "mon-c", 100, 0, 2560, 1440])
    check("推流中：电脑前的人改了第 1 块、新插一块，面板都跟着变", listed(s, {1: "125%", 2: "250%", 3: "100%"}, POLL), now(s))

    # 编号重排的话，面板标的“正在看第 2 块”就指到别的屏幕上，改缩放会改错
    host.write(["NOCAPTURE", "mon-x", 100, 0, 800, 600], [B, "mon-b", 250, 1, 1920, 1080], [C, "mon-c", 100, 0, 2560, 1440])
    check("推流中拔掉第 1 块：别的屏幕编号不变", listed(s, {2: "250%", 3: "100%"}, POLL), now(s))
    check("这时改第 2 块，改的还是原来那块", f.set_scale(s, 2, "200%") == "" and host.percent("mon-b") == 200)
    host.write([A, "mon-a", 125, 1, 3840, 2160], ["NOCAPTURE", "mon-x", 100, 0, 800, 600], [B, "mon-b", 200, 0, 1920, 1080],
               [C, "mon-c", 100, 0, 2560, 1440])
    check("插回来还是第 1 块", listed(s, {1: "125%", 2: "200%", 3: "100%"}, POLL), now(s))

    before = len(host.sets())
    fp = next(iter(office.live.streaming))
    office.live.stream_ended(fp)
    time.sleep(1)
    check("推流断一下（换画质）不改回", len(host.sets()) == before and host.percent("mon-b") == 200)

    s.disconnect()
    (host.dir / "streaming").unlink()
    check("会话结束改回会话前那档，别的屏幕不动", until(lambda: host.percent("mon-b") == 100, 5) and host.percent("mon-a") == 125)
    check("记录删掉", until(lambda: not host.record.exists(), 2))

    s = me.connect(office).session
    check("再连一次，改第 2 块", f.set_scale(s, 2, "200%") == "")
    host.kill()
    check("推流进程被杀：屏幕还是改过的，记录在", host.percent("mon-b") == 200 and host.record.exists())
    host.write([B, "mon-a", 125, 1, 3840, 2160], [A, "mon-b", 200, 0, 1920, 1080])  # 重启后显示器名对调
    host.start()
    check("下次启动改回，按显示器认、不按名字认", until(lambda: host.percent("mon-b") == 100, 5) and host.percent("mon-a") == 125)
    check("记录删掉", until(lambda: not host.record.exists(), 2))
    s.disconnect()

    check("重新订阅上", until(lambda: sum("已回报显示器" in x for x in host.lines) >= 2, 10))
    s = me.connect(office).session
    check("第三次连接，改第 1 块", f.set_scale(s, 1, "200%") == "")
    before = len(host.sets())
    host.write([B, "mon-a", 175, 1, 3840, 2160], [A, "mon-b", 100, 0, 1920, 1080])
    s.disconnect()
    check("电脑前的人改过，会话结束不动", until(lambda: not host.record.exists(), 5) and len(host.sets()) == before
          and host.percent("mon-a") == 175)

    edge_cases(host, f, me, office, listed)

    s = me.connect(office).session
    check("再连一次，改第 1 块", f.set_scale(s, 1, "250%") == "")
    office.live.svc.kill()
    check("组网服务没了也改回", until(lambda: host.percent("mon-a") == 150, 5))


def edge_cases(host: Host, f: ScaleFleet, me, office, listed):
    """2026-12-22 审查时找出来的几种情况，修之前每一种都过不了。最后留一块 150% 的 4K 屏幕、没有会话。"""
    streaming, busy, slow, user = (host.dir / n for n in ("streaming", "busy", "slow", "user"))
    show = lambda percent, *size: host.write([A, "mon-a", percent, 1, *(size or (3840, 2160))])  # noqa: E731

    # 连接时要探测编码器，那几秒桌面复制归它，10 秒一次的清单正赶上就一块都列不出来（用户日志里 13 次开流撞上 2 次）
    show(150)
    busy.touch()
    check("一块都采不了时报 0 块", until(lambda: any("已回报显示器 0 块" in x for x in host.lines), POLL))
    s = me.connect(office).session
    streaming.touch()
    check("紧接着开流：推流中清单会回来，不是整次会话都空着", listed(s, {1: "150%"}, POLL))
    busy.unlink()

    check("改成 200%", f.set_scale(s, 1, "200%") == "")
    show(150, 1920, 1080)  # 游戏把分辨率换成 1080p：系统存的还是“比推荐高两格”，推荐的变成 100%，读出来就是 150%
    s.disconnect()
    streaming.unlink()
    check("会话中换了分辨率：结束时照样改回推荐的那档", until(lambda: host.percent("mon-a") == 100, 5), host.percent("mon-a"))
    check("记录删掉", until(lambda: not host.record.exists(), 2))

    show(150)
    slow.touch()
    s = me.connect(office).session
    check("换回 4K", listed(s, {1: "150%"}, POLL))
    before = len(host.sets())
    asking = threading.Thread(target=f.set_scale, args=(s, 1, "200%"))
    asking.start()
    until(lambda: len(host.sets()) > before, 3)
    s.disconnect()  # 推流进程断开客户端要一会儿，这时缩放改好了；接着改回去比列清单快
    asking.join()
    check("刚改完就断开也改回", until(lambda: host.sets()[before:] == [rf"{A} 200 saved=1", rf"{A} 150 saved=1"], 5), host.sets()[before:])
    slow.unlink()
    s = me.connect(office).session
    check("下次连接看到的是改回以后的", listed(s, {1: "150%"}, POLL))

    check("改成 200%", f.set_scale(s, 1, "200%") == "")
    user.write_text("S-B", encoding="ascii")
    show(125)  # 甲注销、乙登录：看到的是乙自己的缩放
    host.restart()
    time.sleep(1)
    check("换了别人登录：不动他的，也不把欠甲的那笔划掉", host.percent("mon-a") == 125 and host.record.exists())
    user.unlink()
    show(200)
    host.restart()
    check("甲回来再还给他", until(lambda: host.percent("mon-a") == 150, 5) and until(lambda: not host.record.exists(), 2))

    host.kill()
    host.record.write_text('[{"monitor": "mon-a", "original": 150, "ours": 200}]', encoding="ascii")
    show(200)
    host.restart()
    check("早先测试包留下的记录（写的是百分比）也能改回", until(lambda: host.percent("mon-a") == 150, 5)
          and until(lambda: not host.record.exists(), 2))
    s.disconnect()


def main() -> int:
    smoke.build_smoke()
    f = ScaleFleet()
    me, office = f.computer("书房电脑", "alice", "win"), f.computer("办公室电脑", "alice", "win", displays=2)
    host = Host(office.live.hostctl)
    ok = False
    try:
        run(host, f, me, office)
        ok = True
    except AssertionError:
        print("scale_host 说过的：\n    " + "\n    ".join(host.lines[-40:]))
        print("组网服务最后几行：\n" + (office.live.dir / "stdout.txt").read_text(encoding="utf-8", errors="replace")[-2500:])
    finally:
        if host.proc and host.proc.poll() is None:
            host.kill()
        shutil.rmtree(host.dir, ignore_errors=True)
        live._stop_all()
    print("远程调缩放冒烟测试：" + ("通过" if ok else "失败"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
