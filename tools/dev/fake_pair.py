"""本机试主界面用：起假组网和两台“电脑”（组网服务测试构建），打印各自的本机接口地址，一直跑到输入 quit 或 Ctrl+C。

主界面没有 Mac 也能在一台 Windows 上看设备页、点连接、看对方提示条、走首次向导、看本机设置的权限清单：
  python tools/dev/fake_pair.py [--fresh] [--mac-perms none|all]
  set ONEDESK_IPC=<控制端地址> && build\\mlq\\app\\release\\Moonlight.exe            （设备页 / 首次向导）
  set ONEDESK_IPC=<被控端地址> && build\\mlq\\app\\release\\Moonlight.exe --agent    （后台模式提示条）
  set ONEDESK_IPC=<被控端地址> && build\\mlq\\app\\release\\Moonlight.exe            （Mac 那台的本机设置：权限清单）
--fresh：控制端“刚装好”——没登录组网、没开允许被控，主界面会先走首次向导；向导里点登录后 3 秒假浏览器自动完成授权。
--mac-perms：Mac 推流进程回报的权限，默认 all（K-01 的连接流程要它）；none 时 Mac 显示“缺少权限”，
  运行中输入 `grant 屏幕录制` / `grant 辅助功能` 模拟用户在系统设置里授权（R-003 不用重启软件）。

假组网里没有真的推流进程：放行之后的握手会失败（“连不上那台电脑的推流服务”），出画面要真机（K-01 evidence.md）；
本脚本替推流进程订阅 hostctl 指令、收到踢人就回报 Kicked（同验收驱动），被控端的提示条才会按 F1 收起。
只给开发用，不进安装包；组网服务用 build tag fakenet 编，和验收测试同一份（tests/acceptance/live.py）。
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import tempfile
import time
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "acceptance"))
from fakenet import FakeNet  # noqa: E402
from live import BIN, EXE, HOST, Proxy, build  # noqa: E402

PERMS = {"屏幕录制": "screen_recording", "辅助功能": "accessibility"}


def start(net: FakeNet, name: str, os_name: str, ready: bool) -> tuple[subprocess.Popen, Path]:
    """起一台“电脑”，同一个组网账号 alice。ready：已登录、允许被控已打开；否则是刚装好的。返回进程和数据目录。"""
    node = net.add(name, "alice", os_name, logged_in=ready)
    d = Path(tempfile.mkdtemp(prefix="onedesk-dev-"))
    (d / "settings.json").write_text(json.dumps({"schema_version": 1, "allow_control": ready}))
    env = dict(os.environ, ONEDESK_DATA_DIR=str(d), ONEDESK_FAKENET=net.base, ONEDESK_FAKENET_TOKEN=node.token,
               ONEDESK_INSTALL_ID=str(uuid.uuid4()), ONEDESK_FAKE_OS=os_name)
    p = subprocess.Popen([str(BIN / ("onedesk-svc" + EXE))], env=env,
                         stdout=open(d / "stdout.txt", "w", encoding="utf-8"), stderr=subprocess.STDOUT)
    return p, d


def addr(d: Path, p: subprocess.Popen) -> str:
    """等组网服务写出本机接口地址（hostctl.addr 和它同时写好）。"""
    f = d / "ipc.addr"
    deadline = time.monotonic() + 15
    while not f.exists():
        if p.poll() is not None or time.monotonic() > deadline:
            sys.exit(f"组网服务没起来，看 {d / 'stdout.txt'}")
        time.sleep(0.05)
    return f.read_text().strip()


def act_as_stream_process(proxy: Proxy, hostctl: str):
    """扮演推流进程那一端：照做踢人并回报（hostctl 契约，src/protocol/hostctl.proto）。"""
    def on_command(m):
        fp = m.get("kick_client_cert_sha256")
        if fp:
            proxy.watch(hostctl, HOST + "Kicked", {"client_cert_sha256": fp}, lambda _: None)
    proxy.watch(hostctl, HOST + "Commands", {}, on_command)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--fresh", action="store_true", help="控制端刚装好：没登录、没开允许被控（走首次向导）")
    ap.add_argument("--mac-perms", choices=("none", "all"), default="all", help="Mac 推流进程回报的权限")
    args = ap.parse_args()
    build()
    net = FakeNet()
    net.auto_login = 3.0
    proxy = Proxy()
    procs = []
    perms = {k: args.mac_perms == "all" for k in PERMS}
    mac_hostctl = ""

    def report():
        proxy.call(mac_hostctl, HOST + "ReportPermissions", {PERMS[k]: v for k, v in perms.items()})

    try:
        for name, os_name, role, ready in (("书房电脑", "win", "控制端", not args.fresh), ("MacBook Pro", "mac", "被控端", True)):
            p, d = start(net, name, os_name, ready)
            procs.append(p)
            print(f"{role}「{name}」ONEDESK_IPC={addr(d, p)}  日志 {d / 'stdout.txt'}", flush=True)
            hostctl = (d / "hostctl.addr").read_text().strip()
            act_as_stream_process(proxy, hostctl)
            if os_name == "mac":
                mac_hostctl = hostctl
                report()
        print("跑着呢。输入 grant 屏幕录制 / grant 辅助功能 模拟授权，quit 结束", flush=True)
        for line in sys.stdin:
            cmd = line.split()
            if cmd[:1] == ["quit"]:
                return 0
            if len(cmd) == 2 and cmd[0] == "grant" and cmd[1] in perms:
                perms[cmd[1]] = True
                report()
                print(f"已授权：{cmd[1]}", flush=True)
            elif cmd:
                print("不认识：只有 grant 屏幕录制、grant 辅助功能、quit", flush=True)
            if any(p.poll() is not None for p in procs):
                return 1
        while all(p.poll() is None for p in procs):  # 没有标准输入（在后台跑）时一直跑
            time.sleep(0.5)
        return 1
    except KeyboardInterrupt:
        return 0
    finally:
        for p in procs:
            p.kill()
        net.close()


if __name__ == "__main__":
    sys.exit(main())
