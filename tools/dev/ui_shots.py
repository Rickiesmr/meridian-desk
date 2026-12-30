"""把真的主界面各页截成图，浅色、深色各一套：改界面时对着看（design-system.md「立体素材」）。

用法：python tools/dev/ui_shots.py <存图的文件夹> [页 ...]。页：devices shares settings fresh select（下拉展开）more（检查器的更多菜单）
down（选中一台后本机服务断开），
不写就全部；约一分钟。
假组网上的几台“电脑”（fake_pair.py --fleet），主界面跑在看不见的桌面上：屏幕上不出现任何东西，不动系统的鼠标键盘和深浅色。
先编过主界面（tools/build/moonlight.cmd）。只让自己的窗口画自己（PrintWindow），不截屏幕。
"""
from __future__ import annotations

import ctypes as C
import os
import re
import signal
import subprocess
import sys
import tempfile
import threading
import time
import uuid
from pathlib import Path

from app_objects import ROOT, environment
from control_center_smoke import APP, Smoke, save
from tray_quit_smoke import k, launch, u


def pair(fresh: bool) -> tuple[subprocess.Popen, str]:
    """起假组网，返回它和控制端的本机接口地址。"""
    p = subprocess.Popen([sys.executable, "-X", "utf8", "-u", str(ROOT / "tools/dev/fake_pair.py"), "--fresh" if fresh else "--fleet"],
                         stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8")
    ipc = ""
    for line in p.stdout:
        if m := re.search(r"控制端「.*」MERIDIANDESK_IPC=(\S+)", line):
            ipc = m[1]
        if line.startswith("跑着呢"):
            break
    threading.Thread(target=p.stdout.read, daemon=True).start()  # 一直读着，免得管道满了它卡住
    return p, ipc


def main() -> int:
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    out = Path(sys.argv[1]).resolve()
    out.mkdir(parents=True, exist_ok=True)
    pages = sys.argv[2:] or ["devices", "shares", "settings", "fresh", "select", "more", "down"]
    pages.sort(key=lambda p: p == "down")  # 它要停掉大家共用的那个服务，放最后
    name = "md-shots-" + uuid.uuid4().hex[:8]
    desk = u.CreateDesktopW(name, None, None, 0, 0x10000000, None)
    work = tempfile.TemporaryDirectory(prefix="meridiandesk-shots-", ignore_cleanup_errors=True)
    nets, apps, missing = [], [], []
    try:
        ipcs = {}
        for fresh in sorted({p == "fresh" for p in pages}, reverse=True):  # --fleet 的最后起，down 停的是 nets[-1]
            net, ipcs[fresh] = pair(fresh)
            nets.append(net)
        for page in pages:
            for scheme in ("light", "dark"):
                tmp = Path(work.name, f"{page}-{scheme}")
                tmp.mkdir()
                (tmp / "portable.dat").touch()  # 设置、证书都放这里，不读也不写用户自己的
                os.chdir(tmp)
                env = dict(environment(), MERIDIANDESK_IPC=ipcs[page == "fresh"], MERIDIANDESK_COLOR_SCHEME=scheme, MERIDIANDESK_NO_MATERIAL="1",
                           MERIDIANDESK_START_VIEW="settings" if page in ("settings", "select") else "devices", TEMP=str(tmp), TMP=str(tmp))
                apps.append((page, scheme, launch(APP, name, env, "")))
        os.chdir(ROOT)

        def shoot():
            u.SetThreadDpiAwarenessContext(C.c_void_p(-4))
            u.SetThreadDesktop(desk)  # 只能给没有窗口的线程用，所以单开一个
            for page, scheme, app in apps:
                smoke = Smoke(name, app.pid, Path(work.name), None)
                h = smoke.window("Meridian Desk", 20)
                if not h:
                    missing.append(f"{page}-{scheme}")
                    continue
                time.sleep(2.5)  # 进场动画走完、设备都上线
                if page == "shares":
                    smoke.uia("invoke", "分享管理")
                elif page in ("devices", "more", "down"):
                    smoke.uia("invoke", "MacBook Pro*", *(["更多*"] if page == "more" else []))
                elif page == "select":
                    smoke.uia("invoke", "默认分辨率")
                if page == "down" and scheme == "light":  # 两个窗口连的是同一个服务，停一次
                    nets[-1].stdin.write("stop\n")
                    nets[-1].stdin.flush()
                time.sleep(1.5)
                save(h, out / f"{page}-{scheme}.png")
        t = threading.Thread(target=shoot)
        t.start()
        t.join(180)
    finally:
        os.chdir(ROOT)
        for *_, a in apps:
            k.TerminateProcess(a.process, 1)
            k.WaitForSingleObject(a.process, 5000)
        for lock in Path(work.name).glob("*/meridiandesk-agent.lock"):  # 主界面会自己拉一个后台模式，锁文件第一行是它的进程号
            try:
                os.kill(int(lock.read_text().split()[0]), signal.SIGTERM)
            except (OSError, ValueError, IndexError):
                pass
        for n in nets:
            try:
                n.communicate("quit\n", timeout=10)
            except (subprocess.TimeoutExpired, ValueError, OSError):
                n.kill()
        u.CloseDesktop(desk)
        work.cleanup()
    print("没截到：" + "、".join(missing) if missing else f"存到 {out}")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
