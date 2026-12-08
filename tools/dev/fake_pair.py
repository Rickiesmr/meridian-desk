"""本机试主界面用：起假组网和两台“电脑”（组网服务测试构建），打印各自的本机接口地址，一直跑到 Ctrl+C。

主界面没有 Mac 也能在一台 Windows 上看设备页、点连接、看对方提示条：
  python tools/dev/fake_pair.py
  set ONEDESK_IPC=<控制端地址> && build\\mlq\\app\\release\\Moonlight.exe            （设备页）
  set ONEDESK_IPC=<被控端地址> && build\\mlq\\app\\release\\Moonlight.exe --agent    （后台模式提示条）
假组网里没有真的推流进程：放行之后的握手会失败（“连不上那台电脑的推流服务”），出画面要真机（K-01 evidence.md）；
本脚本替推流进程订阅 hostctl 指令、收到踢人就回报 Kicked（同验收驱动），被控端的提示条才会按 F1 收起。
只给开发用，不进安装包；组网服务用 build tag fakenet 编，和验收测试同一份（tests/acceptance/live.py）。
"""
from __future__ import annotations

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


def start(net: FakeNet, name: str, os_name: str) -> tuple[subprocess.Popen, Path]:
    """起一台“电脑”：允许被控已打开，同一个组网账号 alice。返回进程和数据目录。"""
    node = net.add(name, "alice", os_name)
    d = Path(tempfile.mkdtemp(prefix="onedesk-dev-"))
    (d / "settings.json").write_text(json.dumps({"schema_version": 1, "allow_control": True}))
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
    build()
    net = FakeNet()
    proxy = Proxy()
    procs = []
    try:
        for name, os_name, role in (("书房电脑", "win", "控制端"), ("MacBook Pro", "mac", "被控端")):
            p, d = start(net, name, os_name)
            procs.append(p)
            print(f"{role}「{name}」ONEDESK_IPC={addr(d, p)}  日志 {d / 'stdout.txt'}", flush=True)
            act_as_stream_process(proxy, (d / "hostctl.addr").read_text().strip())
        print("跑着呢，Ctrl+C 结束", flush=True)
        while all(p.poll() is None for p in procs):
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
