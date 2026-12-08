"""驱动层接真实组件的那一半：编测试构建、起组网服务进程、经 testproxy 调本机接口，
并扮演每台电脑的主界面、后台模式和推流进程（specs/001-一体化远控/design.md「验收驱动层架构」）。

driver.py 里的动作只用这里的东西；用例不直接碰这里。
"""
from __future__ import annotations

import atexit
import hashlib
import json
import os
import re
import secrets
import shutil
import subprocess
import tempfile
import threading
import time
import uuid
from pathlib import Path

from fakenet import FakeNet

ROOT = Path(__file__).resolve().parents[2]
BIN = ROOT / "build" / "acceptance"
EXE = ".exe" if os.name == "nt" else ""

_build_lock = threading.Lock()
_built = False
_procs: list[subprocess.Popen] = []


def _go() -> str:
    for c in (shutil.which("go"), r"C:\Program Files\Go\bin\go.exe", "/usr/local/go/bin/go"):
        if c and Path(c).exists():
            return c
    raise RuntimeError("找不到 go，装好 Go 再跑验收测试")


def build():
    """每次运行编一次组网服务和 testproxy 的测试构建（build tag fakenet，发布构建里没有假组网）。"""
    global _built
    with _build_lock:
        if _built:
            return
        BIN.mkdir(parents=True, exist_ok=True)
        for name, pkg in (("onedesk-svc", "./cmd/onedesk-svc"), ("testproxy", "./cmd/testproxy")):
            subprocess.run([_go(), "build", "-tags", "fakenet", "-o", str(BIN / (name + EXE)), pkg],
                           cwd=ROOT / "src" / "svc", check=True)
        _built = True


@atexit.register
def _stop_all():
    for p in _procs:
        if p.poll() is None:
            p.kill()
    for p in _procs:
        try:
            p.wait(5)
        except subprocess.TimeoutExpired:
            pass


def _start(args, **kw) -> subprocess.Popen:
    p = subprocess.Popen(args, **kw)
    _procs.append(p)
    return p


# ---- 界面文字（errors.md 是错误码、状态标签和界面文字的唯一来源） ----

def _texts():
    md = (ROOT / "src" / "protocol" / "errors.md").read_text(encoding="utf-8")
    codes, labels = {}, {}
    section = None
    for line in md.splitlines():
        if line.startswith("## "):
            section = line[3:].strip()
        m = re.match(r"\|\s*`([A-Za-z_]+)`\s*\|\s*([^|]+?)\s*\|", line)
        if m and section == "错误码":
            codes[m[1]] = m[2]
        elif m and section == "状态标签":
            labels[m[1]] = re.sub(r"（.*?）", "", m[2]).strip()
    return codes, labels


CODE_TEXT, LABEL_TEXT = _texts()


def code_text(code: str, detail: str = "") -> str:
    return CODE_TEXT.get(code, code).replace("{显示名}", detail).replace("{}", detail)


# ---- testproxy 客户端 ----

class Proxy:
    """一个 testproxy 进程，多台电脑共用（每次调用带目标地址）。"""

    def __init__(self):
        self.p = _start([str(BIN / ("testproxy" + EXE))], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                        text=True, encoding="utf-8", bufsize=1)
        self.next = 0
        self.lock = threading.Lock()
        self.handlers: dict[int, tuple] = {}
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.p.stdout:
            m = json.loads(line)
            with self.lock:
                h = self.handlers.get(m["id"])
            if h is None:
                continue
            on_msg, on_end = h
            if m.get("end"):
                with self.lock:
                    self.handlers.pop(m["id"], None)
                on_end(m.get("error"))
            else:
                on_msg(m["msg"])

    def _send(self, req: dict):
        with self.lock:
            self.p.stdin.write(json.dumps(req, ensure_ascii=False) + "\n")
            self.p.stdin.flush()

    def watch(self, target: str, method: str, body: dict, on_msg, on_end=lambda err: None) -> int:
        with self.lock:
            self.next += 1
            rid = self.next
            self.handlers[rid] = (on_msg, on_end)
        self._send({"id": rid, "target": target, "method": method, "body": body})
        return rid

    def cancel(self, rid: int):
        self._send({"id": rid, "cancel": True})

    def call(self, target: str, method: str, body: dict | None = None, timeout: float = 15) -> dict:
        done = threading.Event()
        out: dict = {}

        def on_end(err):
            out["error"] = err
            done.set()

        self.watch(target, method, body or {}, lambda m: out.setdefault("msg", m), on_end)
        if not done.wait(timeout):
            raise TimeoutError(f"{method} {timeout} 秒没回")
        if out.get("error"):
            raise RuntimeError(f"{method}：{out['error']}")
        return out.get("msg", {})


IPC = "/onedesk.ipc.v1.Onedesk/"
HOST = "/onedesk.hostctl.v1.HostCtl/"


class Live:
    """一台“电脑”的真实组件：组网服务进程 + 驱动扮演的主界面、后台模式、推流进程。"""

    def __init__(self, net: FakeNet, proxy: Proxy, name: str, owner: str, os_name: str, ready: bool):
        self.net, self.proxy, self.os = net, proxy, os_name
        self.node = net.add(name, owner, os_name, logged_in=ready)
        self.dir = Path(tempfile.mkdtemp(prefix="onedesk-acc-"))
        (self.dir / "settings.json").write_text(json.dumps({"schema_version": 1, "allow_control": ready}))
        self.env = dict(os.environ, ONEDESK_DATA_DIR=str(self.dir), ONEDESK_FAKENET=net.base,
                        ONEDESK_FAKENET_TOKEN=self.node.token, ONEDESK_INSTALL_ID=str(uuid.uuid4()), ONEDESK_FAKE_OS=os_name)
        # 推流客户端证书：每台电脑一张（主界面所在用户的目录里），这里只需要指纹
        self.cert_fp = hashlib.sha256(secrets.token_bytes(32)).hexdigest()
        # Mac 推流进程查到的系统权限（hostctl.ReportPermissions）；新造的电脑权限齐全，刚装好的都没授权
        self.perms = {"屏幕录制": ready, "辅助功能": ready}

        self.lock = threading.Condition()
        self.account: dict = {}
        self.devices: list = []
        self.devices_at = 0.0
        self.banner: dict | None = None
        self.asks: list = []
        self.kicked: list[str] = []
        self._boot()
        if os_name == "win":
            self.start_host()
        self.start_session()

    def _boot(self):
        """开机：起组网服务（系统服务开机就跑），主界面订阅账号和设备列表。"""
        for f in ("ipc.addr", "hostctl.addr"):
            (self.dir / f).unlink(missing_ok=True)
        with self.lock:
            self.devices, self.devices_at, self.banner, self.asks = [], 0.0, None, []
        self.svc = _start([str(BIN / ("onedesk-svc" + EXE))], env=self.env,
                          stdout=open(self.dir / "stdout.txt", "a", encoding="utf-8"), stderr=subprocess.STDOUT)
        self.ipc = self._addr("ipc.addr")
        self.hostctl = self._addr("hostctl.addr")
        self.proxy.watch(self.ipc, IPC + "WatchAccount", {}, self._on("account"))
        self.proxy.watch(self.ipc, IPC + "WatchDevices", {}, self._on_devices)

    def start_host(self):
        """推流进程起来：订阅指令，Mac 上回报权限。Win 推流进程开机就在（登录界面也在），Mac 的是用户 LaunchAgent，登录后才起。"""
        self.proxy.watch(self.hostctl, HOST + "Commands", {}, self._on_command)
        self.report_permissions()

    def start_session(self):
        """有人登录到屏幕前：后台模式起来（开机登录后常驻）；Mac 推流进程也随登录起来。"""
        if self.os == "mac":
            self.start_host()
        self.proxy.watch(self.ipc, IPC + "WatchHost", {}, self._on_host)

    def report_permissions(self):
        if self.os == "mac":
            self.proxy.call(self.hostctl, HOST + "ReportPermissions",
                            {"screen_recording": self.perms["屏幕录制"], "accessibility": self.perms["辅助功能"]})

    def reboot(self):
        """重启：组网服务随系统停掉再起来；屏幕前没人登录，后台模式不在。Win 推流进程在登录界面就起来，Mac 的要等登录。"""
        self.net.update(lambda: (setattr(self.node, "online", False), self.node.listen.clear(),
                                 setattr(self.node, "console_user", False)))
        self.svc.kill()
        self.svc.wait(10)
        # 别的电脑先看到它离线，再看到它重新上线（不然重启快到别人察觉不到）
        self.net.wait_acked([n.token for n in self.net.nodes.values() if n.listen])
        self._boot()
        if self.os == "win":
            self.start_host()

    def log_in(self):
        self.net.update(lambda: setattr(self.node, "console_user", True))
        self.start_session()
        self.net.wait_acked([n.token for n in self.net.nodes.values() if n.listen])

    def _addr(self, file: str, timeout: float = 15) -> str:
        f = self.dir / file
        deadline = time.monotonic() + timeout
        while not f.exists():
            if self.svc.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError(f"组网服务没起来：{(self.dir / 'stdout.txt').read_text(errors='replace')[-2000:]}")
            time.sleep(0.05)
        return f.read_text().strip()

    def _on(self, attr):
        def f(m):
            with self.lock:
                setattr(self, attr, m)
                self.lock.notify_all()
        return f

    def _on_devices(self, m):
        with self.lock:
            self.devices = m.get("devices") or []
            self.devices_at = time.monotonic()
            self.lock.notify_all()

    # 后台模式：显示提示条后立刻回报（最薄的提示条，K-01）；记下允许弹窗队列
    def _on_host(self, m):
        if m.get("show_banner"):
            b = m["show_banner"]
            with self.lock:
                self.banner = b
                self.lock.notify_all()
            self.proxy.watch(self.ipc, IPC + "ReportBannerShown", {"request_id": b["request_id"]}, lambda _: None)
        elif "hide_banner_reason" in m:  # 未设置的 oneof 成员 protojson 不输出
            with self.lock:
                if self.banner and self.banner["request_id"] == m["hide_banner_reason"]:
                    self.banner = None
                self.lock.notify_all()
        if m.get("ask_queue") is not None:
            with self.lock:
                self.asks = (m["ask_queue"] or {}).get("asks") or []
                self.lock.notify_all()

    # 推流进程：踢人指令照做并回报 Kicked
    def _on_command(self, m):
        fp = m.get("kick_client_cert_sha256")
        if fp:
            with self.lock:
                self.kicked.append(fp)
            self.proxy.watch(self.hostctl, HOST + "Kicked", {"client_cert_sha256": fp}, lambda _: None)

    def wait(self, cond, timeout: float = 10) -> bool:
        with self.lock:
            return self.lock.wait_for(cond, timeout)

    def settled_devices(self, quiet: float = 0.5, timeout: float = 5) -> list:
        """等所有电脑都应用了最新的组网状态，再等设备列表安静 quiet 秒（握手、订阅状态是异步的），返回最后一张表。"""
        self.net.wait_acked([n.token for n in self.net.nodes.values() if n.listen])
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            with self.lock:
                age = time.monotonic() - self.devices_at
                if self.devices_at and age >= quiet:
                    return list(self.devices)
            time.sleep(0.05)
        with self.lock:
            return list(self.devices)
