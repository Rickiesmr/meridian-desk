"""驱动层接真实组件的那一半：编测试构建、起组网服务进程、经 testproxy 调本机接口，
并扮演每台电脑的主界面、后台模式和推流进程（specs/001-一体化远控/design.md「验收驱动层架构」）。

driver.py 里的动作只用这里的东西；用例不直接碰这里。
"""
from __future__ import annotations

import atexit
import base64
import hashlib
import http.server
import json
import os
import re
import secrets
import shutil
import signal
import subprocess
import sys
import tempfile
import threading
import time
import uuid
from pathlib import Path

from fakenet import FakeNet

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "build"))
import stamp  # noqa: E402  tools/build/stamp.py：版本号、提交哈希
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
        # 版本号、提交哈希按发布构建的同一套规则写进去（tools/build/stamp.py），“关于”页测的就是发布包会显示的东西（T-R015-1）
        ldflags = stamp.go_ldflags({"releaseKey": "", "updateToken": ""})  # 测试构建的发布页公钥由驱动经环境变量给（ReleasePage）
        for name, pkg in (("meridiandesk-svc", "./cmd/meridiandesk-svc"), ("testproxy", "./cmd/testproxy")):
            subprocess.run([_go(), "build", "-tags", "fakenet", "-ldflags", ldflags, "-o", str(BIN / (name + EXE)), pkg],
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
    codes, labels, inspector, stream, share, send = {}, {}, {}, {}, {}, {}
    section = None
    for line in md.splitlines():
        if line.startswith("## "):
            section = line[3:].strip()
        m = re.match(r"\|\s*`([A-Za-z0-9_]+)`\s*\|\s*([^|]+?)\s*\|", line)
        if m and section == "错误码":
            codes[m[1]] = m[2]
        elif m and section == "状态标签":
            labels[m[1]] = re.sub(r"（.*?）", "", m[2]).strip()
        elif m and section == "检查器说明":
            inspector[m[1]] = m[2]
        elif m and section == "串流窗口":
            stream[m[1]] = m[2]
        elif m and section == "分享管理":
            share[m[1]] = m[2]
        elif m and section == "发送浮窗":
            send[m[1]] = m[2]
    return codes, labels, inspector, stream, share, send


CODE_TEXT, LABEL_TEXT, INSPECTOR_TEXT, STREAM_TEXT, SHARE_TEXT, SEND_TEXT = _texts()


def _section(title: str) -> dict:
    """errors.md 里一节“取值 | 界面文字”表（R-035 起新加的节用它读，不再往 _texts 里加分支）。"""
    md = (ROOT / "src" / "protocol" / "errors.md").read_text(encoding="utf-8")
    out, inside = {}, False
    for line in md.splitlines():
        if line.startswith("## "):
            inside = line[3:].strip() == title
        m = re.match(r"\|\s*`([A-Za-z0-9_]+)`\s*\|\s*([^|]+?)\s*\|", line)
        if m and inside:
            out[m[1]] = m[2]
    return out


SHELF_TEXT = _section("文件传输")  # 串流工具条上的文件传输（R-035）


def moonlight_defaults() -> dict:
    """主界面串流的默认画质：就是 moonlight 的 StreamingPreferences 在没存过设置时的值（主界面不另设，design.md K-04）。
    从 moonlight 源码读，不在驱动里另抄一份：有人改了默认值（比如改成 720p），T-R007-1 跟着变红。"""
    src = (ROOT / "upstream/moonlight-qt/app/settings/streamingpreferences.cpp").read_text(encoding="utf-8")

    def default(key: str) -> str:
        return re.search(r"settings\.value\(" + key + r",\s*([^)]+?)\)", src)[1].strip()

    w, h, fps = int(default("SER_WIDTH")), int(default("SER_HEIGHT")), int(default("SER_FPS"))
    return {"width": w, "height": h, "fps": fps, "bitrate_kbps": _default_bitrate(w, h, fps),
            "audio_to_client": default("SER_HOSTAUDIO") == "false"}  # 不在被控端放声音 = 声音推给控制端


def _default_bitrate(width: int, height: int, fps: int) -> int:
    """moonlight StreamingPreferences::getDefaultBitrate（不开 YUV444）的同一算法。"""
    rate = (fps if fps <= 60 else (fps / 60) ** 0.5 * 60) / 30
    table = [(640 * 360, 1), (854 * 480, 2), (1280 * 720, 5), (1920 * 1080, 10), (2560 * 1440, 20), (3840 * 2160, 40)]
    px = width * height
    factor = table[-1][1]
    for i, (pixels, f) in enumerate(table):
        if px <= pixels:
            if px == pixels or i == 0:
                factor = f
            else:  # 落在两档之间：线性插值
                factor = (px - table[i - 1][0]) / (pixels - table[i - 1][0]) * (f - table[i - 1][1]) + table[i - 1][1]
            break
    return round(factor * rate) * 1000

# 设备间协议大版本 → 第一个支持它的一体远控版本（假组网注入的表，peer.proto 文件头，D-14）
VERSION_TABLE = "1=0.1;2=2.0"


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


IPC = "/meridiandesk.ipc.v1.MeridianDesk/"
HOST = "/meridiandesk.hostctl.v1.HostCtl/"


def poll(cond, timeout: float) -> bool:
    """每 50 毫秒看一次 cond，timeout 秒内成立返回 True。给不会通知的条件用（文件出现、消失）。"""
    deadline = time.monotonic() + timeout
    while not cond():
        if time.monotonic() > deadline:
            return False
        time.sleep(0.05)
    return True


def read_addr(f: Path, tries: int = 100) -> str:
    """读组网服务刚写出的地址文件。Windows 上文件刚改名到位时可能被杀毒软件扫描短暂锁住（PermissionError），过一会儿再读；
    hostctl.addr 比本机接口的地址文件晚写一点，还没出现时（FileNotFoundError）也等（tools/dev/fake_pair.py 2026-12-11 撞上过）。"""
    for _ in range(tries - 1):
        try:
            return f.read_text().strip()
        except (PermissionError, FileNotFoundError):
            time.sleep(0.05)
    return f.read_text().strip()


class ReleasePage:
    """扮演发布页（R-014）：update.json、它的签名 update.json.sig、安装包，挂在回环地址的 http 上。
    每个假组网一个（同一个用例里的电脑看同一个发布页，用例之间互不影响），签名用的是这里随机生成的 ECDSA P-256 私钥，
    公钥经 MERIDIANDESK_UPDATE_KEY 给测试构建的组网服务——和发布构建写死发布证书公钥是同一套校验（src/svc/update）。"""

    def __init__(self):
        from cryptography.hazmat.primitives import serialization
        from cryptography.hazmat.primitives.asymmetric import ec
        self._key = ec.generate_private_key(ec.SECP256R1())
        der = self._key.public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo)
        self.pub = base64.b64encode(der).decode()
        self.files: dict[str, bytes] = {}
        page = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def do_GET(self):
                body = page.files.get(self.path)
                self.send_response(200 if body is not None else 404)
                self.send_header("Content-Length", str(len(body or b"")))
                self.end_headers()
                self.wfile.write(body or b"")

            def log_message(self, *a):
                pass

        self._srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        threading.Thread(target=self._srv.serve_forever, daemon=True).start()
        self.base = f"http://127.0.0.1:{self._srv.server_address[1]}"
        self.manifest_url = self.base + "/update.json"

    @classmethod
    def of(cls, net: FakeNet) -> "ReleasePage":
        if getattr(net, "release_page", None) is None:
            net.release_page = cls()
        return net.release_page

    def publish(self, version: str, notes: str = "修复了 Mac 上偶尔没有声音的问题。", forged: bool = False):
        """发布一个版本：两个平台各一个安装包（内容随便，只要和清单里的大小、SHA-256 一致），清单用发布页私钥签名。
        forged：用另一把随机私钥签（别人伪造的发布）。"""
        from cryptography.hazmat.primitives import hashes
        from cryptography.hazmat.primitives.asymmetric import ec
        files = {}
        for os_name, ext in (("win", "msi"), ("mac", "pkg")):
            body = f"meridiandesk {version} {os_name}".encode()
            path = f"/meridiandesk-{version}-{os_name}.{ext}"
            self.files[path] = body
            files[os_name] = {"url": self.base + path, "size": len(body), "sha256": hashlib.sha256(body).hexdigest()}
        manifest = json.dumps({"version": version, "notes": notes, "files": files}, ensure_ascii=False).encode()
        self.files["/update.json"] = manifest
        key = ec.generate_private_key(ec.SECP256R1()) if forged else self._key
        self.files["/update.json.sig"] = key.sign(manifest, ec.ECDSA(hashes.SHA256()))

    def swap_packages(self, version: str):
        """把已发布版本的安装包换成别的内容，清单和签名不动（发布页或下载途中被人换了包）。长度不变，只靠哈希才看得出来。"""
        for path in [p for p in self.files if p.startswith(f"/meridiandesk-{version}-")]:
            self.files[path] = bytes(b ^ 1 for b in self.files[path])


class Live:
    """一台“电脑”的真实组件：组网服务进程 + 驱动扮演的主界面、后台模式、推流进程。"""

    def __init__(self, net: FakeNet, proxy: Proxy, name: str, owner: str, os_name: str, ready: bool,
                 protocol: str = "1.0", filevault: bool = False, edition: str = "pro", displays: int = 1,
                 ipv6: bool = True):
        self.net, self.proxy, self.os = net, proxy, os_name
        self.node = net.add(name, owner, os_name, logged_in=ready)
        self.node.filevault, self.node.edition = filevault, edition
        self.install_id = str(uuid.uuid4())
        self.dir = Path(tempfile.mkdtemp(prefix="meridiandesk-acc-"))
        (self.dir / "settings.json").write_text(json.dumps({"schema_version": 1, "allow_control": ready}))
        self.env = dict(os.environ, MERIDIANDESK_DATA_DIR=str(self.dir), MERIDIANDESK_FAKENET=net.base,
                        MERIDIANDESK_FAKENET_TOKEN=self.node.token, MERIDIANDESK_INSTALL_ID=self.install_id, MERIDIANDESK_FAKE_OS=os_name,
                        MERIDIANDESK_FAKE_PROTOCOL=protocol, MERIDIANDESK_FAKE_VERSION_TABLE=VERSION_TABLE,
                        MERIDIANDESK_UPDATE_URL=ReleasePage.of(net).manifest_url, MERIDIANDESK_UPDATE_KEY=ReleasePage.of(net).pub,
                        # 公网直连（R-036）：有公网 IPv6 时组网服务拿回环 ::1 当公网地址，没有时设 none
                        MERIDIANDESK_FAKE_IPV6="::1" if ipv6 else "none")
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
        self.attempts: list = []  # 连到这台电脑的控制端连接尝试（driver.Attempt），断开时核对控制端看到的结果
        self.streaming: dict[str, str] = {}  # 推流进程正在推的画面：证书指纹 → 控制端电脑名
        self.stream_info: dict[str, dict] = {}  # 同上：证书指纹 → 开流时控制端要的画质（width、height、fps、bitrate_kbps）
        self.displays = displays  # 这台电脑接了几块显示器（推流进程回报，hostctl.ReportDisplays）
        self.capture = 0  # 推流进程正在采集的显示器编号（Sunshine 同一时间只采一块）
        self.clip = ""  # 这台电脑的系统剪贴板（主界面、后台模式写入；用户复制）
        self.clip_image = b""  # 剪贴板里对方同步过来的图片（2026-12-11 起图片也同步）
        self.clip_seq = 0  # 本机发出的剪贴板序号（主界面、后台模式各自单调递增，这里合用一个）
        self.downloads: list = []  # 主界面会话中收下的文件（R-031）：（文件名，内容）
        self.partial: dict = {}  # 还没收完的：传输编号 → 已收到的字节
        self.shelf: dict = {}  # 控制端文件传输面板里放上去的（R-035）：编号 →（文件名，内容，大小）
        self.offers: list = []  # 被控端：控制端放上来的文件清单（HostEvent.file_offers）
        self.offer_ids: dict = {}  # 被控端：见过的文件名 → 编号（对方移除后还能拿旧编号去要，测 FILE_GONE）
        self.got: list = []  # 被控端：下载下来的文件：（文件名，内容）
        self.host_shelf: dict = {}  # 被控端：后台模式放上的、在本机复制的文件（R-035 反方向）：编号 →（文件名，内容）
        self.peer_offers: list = []  # 控制端：被控端放上的文件清单（ConnectUpdate.peer_offers）
        self.last_banner_rid = ""  # 最近一次提示条的会话编号（会话断开后发送浮窗里还拖得进来）
        self.held_kicks: list[str] | None = None  # 不为 None 时踢人指令攒着不执行（T-C4-1）
        self.held_reports: list[dict] | None = None  # 不为 None 时提示条回报攒着不发（T-C4-3）
        self.pairings: dict[str, tuple[str, str]] = {}  # 推流进程正在做的 PIN 配对：配对编号 →（iPhone 上显示的 PIN，手机证书指纹）
        self.host_rid = None  # 推流进程订阅 Commands 的那条流
        self.agent_rid = None  # 后台模式订阅 WatchHost 的那条流
        self.notices: list[dict] = []  # 后台模式收到的通知（HostEvent.notice，R-013）
        self.host_at = 0.0             # 后台模式最近一次收到事件的时刻（读通知时等它安静）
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
        self.svc = _start([str(BIN / ("meridiandesk-svc" + EXE))], env=self.env,
                          stdout=open(self.dir / "stdout.txt", "a", encoding="utf-8"), stderr=subprocess.STDOUT)
        self.ipc = self._addr("ipc.addr")
        self.hostctl = self._addr("hostctl.addr")
        self.proxy.watch(self.ipc, IPC + "WatchAccount", {}, self._on("account"))
        self.proxy.watch(self.ipc, IPC + "WatchDevices", {}, self._on_devices)

    def start_host(self):
        """推流进程起来：订阅指令，Mac 上回报权限，回报能采集的显示器。
        Win 推流进程开机就在（登录界面也在），Mac 的是用户 LaunchAgent，登录后才起。"""
        self.host_rid = self.proxy.watch(self.hostctl, HOST + "Commands", {}, self._on_command, self._on_commands_end)
        self.report_permissions()
        self.proxy.call(self.hostctl, HOST + "ReportDisplays", {"displays": self.display_list()})

    def display_list(self) -> list[dict]:
        """推流进程能采集的显示器。多块时故意把主显示器放在第 2 块：默认推的是主显示器，不是第一块。"""
        primary = 1 if self.displays == 1 else 2
        return [{"index": i, "primary": i == primary, "width": 2560 if i == primary else 1920,
                 "height": 1440 if i == primary else 1080} for i in range(1, self.displays + 1)]

    def primary_index(self) -> int:
        return next(d["index"] for d in self.display_list() if d["primary"])

    def start_session(self):
        """有人登录到屏幕前：后台模式起来（开机登录后常驻）；Mac 推流进程也随登录起来。"""
        if self.os == "mac":
            self.start_host()
        self.agent_rid = self.proxy.watch(self.ipc, IPC + "WatchHost", {}, self._on_host)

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
        # 开了 FileVault 的 Mac 停在解锁界面：系统还没解密，组网服务起不来，整台电脑离线（R-011）
        self.sealed = self.os == "mac" and self.node.filevault
        if self.sealed:
            return
        self._boot()
        if self.os == "win":
            self.start_host()

    def log_in(self):
        self.net.update(lambda: setattr(self.node, "console_user", True))
        if getattr(self, "sealed", False):  # FileVault 解锁即登录：系统解密后组网服务才起来
            self.sealed = False
            self._boot()
        self.start_session()
        self.net.wait_acked([n.token for n in self.net.nodes.values() if n.listen])

    def _addr(self, file: str, timeout: float = 15) -> str:
        f = self.dir / file
        deadline = time.monotonic() + timeout
        while not f.exists():
            if self.svc.poll() is not None or time.monotonic() > deadline:
                raise RuntimeError(f"组网服务没起来：{(self.dir / 'stdout.txt').read_text(errors='replace')[-2000:]}")
            time.sleep(0.05)
        return read_addr(f)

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

    # 后台模式：每次收到 show_banner 都在“画好”后带着 request_id、show_seq 回报（ipc.proto），要不要这次回报由组网服务定；
    # 记下允许弹窗队列
    def push_chunks(self, rid: str, tid: str, name: str, data: bytes) -> str:
        """后台模式按 1 MB 一块调 ipc.SendFileChunk 推给控制端（R-031 的路），上一块回成功才发下一块；返回错误码，成功为空。"""
        off = 0
        while True:
            piece = data[off:off + (1 << 20)]
            last = off + len(piece) >= len(data)
            r = self.proxy.call(self.ipc, IPC + "SendFileChunk", {
                "request_id": rid, "transfer_id": tid, "name": name, "size": len(data),
                "offset": off, "data": base64.b64encode(piece).decode(), "last": last})
            if r.get("code") or last:
                return r.get("code", "")
            off += len(piece)

    def _on_host(self, m):
        with self.lock:
            self.host_at = time.monotonic()
            if m.get("notice"):
                self.notices.append(m["notice"])
        if m.get("show_banner"):
            b = m["show_banner"]
            with self.lock:
                self.banner = b
                self.last_banner_rid = b["request_id"]
                self.lock.notify_all()
            report = {"request_id": b["request_id"], "show_seq": b.get("show_seq", 0)}
            with self.lock:
                if self.held_reports is not None:
                    self.held_reports.append(report)
                    return
            self.proxy.watch(self.ipc, IPC + "ReportBannerShown", report, lambda _: None)
        elif "hide_banner_reason" in m:  # 未设置的 oneof 成员 protojson 不输出
            with self.lock:
                if self.banner and self.banner["request_id"] == m["hide_banner_reason"]:
                    self.banner = None
                self.lock.notify_all()
        if m.get("clipboard"):  # 后台模式把控制端复制的文字（或图片）写进本机剪贴板（D-13）
            with self.lock:
                self.clip = m["clipboard"].get("text", "")
                self.clip_image = base64.b64decode(m["clipboard"].get("image", ""))
                self.lock.notify_all()
        if "file_offers" in m:  # 控制端放上来的文件清单，整份替换（R-035）
            offers = (m["file_offers"] or {}).get("offers") or []
            with self.lock:
                self.offers = offers
                self.offer_ids.update({o["name"]: o["offer_id"] for o in offers})
                self.lock.notify_all()
        if m.get("file_wanted"):  # 控制端要本机放上的文件（R-035 反方向）：后台模式按块推过去（换个线程，读线程不能等回复）
            fw = m["file_wanted"]
            got = self.host_shelf.get(fw["offer_id"])
            if got:
                threading.Thread(target=self.push_chunks, args=(fw["request_id"], fw["transfer_id"], got[0], got[1]),
                                 daemon=True).start()
        if m.get("ask_queue") is not None:
            with self.lock:
                self.asks = (m["ask_queue"] or {}).get("asks") or []
                self.lock.notify_all()

    # 推流进程：踢人指令照做（画面停）并回报 Kicked；指令流断了就断开全部客户端（F2，真代码在 src/host，冒烟 src/host/test/smoke.py）
    def _on_command(self, m):
        if m.get("submit_pin"):  # 主人输了 PIN：推流进程拿它完成那次配对（Sunshine nvhttp::pin），再回报结果
            sp = m["submit_pin"]
            with self.lock:
                pin, fp = self.pairings.pop(sp.get("pairing_id", ""), ("", ""))
            ok = bool(pin) and sp.get("pin") == pin
            self.proxy.watch(self.hostctl, HOST + "PairingFinished", {
                "pairing_id": sp.get("pairing_id", ""), "ok": ok, "client_cert_sha256": fp if ok else "",
                "code": "" if ok else "PIN_WRONG"}, lambda _: None)
            return
        if m.get("switch_display_index"):  # 换采集的显示器，不断流（补丁 host-switch-display）
            with self.lock:
                self.capture = m["switch_display_index"]
                self.lock.notify_all()
            return
        fp = m.get("kick_client_cert_sha256")
        if fp:
            with self.lock:
                self.kicked.append(fp)
                if self.held_kicks is not None:
                    self.held_kicks.append(fp)
                    self.lock.notify_all()
                    return
                self.streaming.pop(fp, None)
                self.stream_info.pop(fp, None)
                self.lock.notify_all()
            self.proxy.watch(self.hostctl, HOST + "Kicked", {"client_cert_sha256": fp}, lambda _: None)

    def _on_commands_end(self, _err):
        with self.lock:
            self.streaming.clear()
            self.stream_info.clear()
            self.lock.notify_all()

    def stream_started(self, fp: str, who: str, quality: dict, display: int):
        """推流进程放行了一次开流：按控制端要的画质推，采集 AuthorizeStream 回的显示器（0 是主显示器）。"""
        with self.lock:
            self.streaming[fp] = who
            self.stream_info[fp] = dict(quality)
            self.capture = display or self.primary_index()
            self.lock.notify_all()

    def stream_ended(self, fp: str, graceful: bool = True):
        """控制端的串流窗口断开（调画质时 moonlight 先断开再按新画质开流），推流进程回报 StreamEnded。
        graceful 为假：断网，推流进程收不到客户端的包、自己判定断开（R-018）。"""
        with self.lock:
            self.streaming.pop(fp, None)
            self.stream_info.pop(fp, None)
        self.proxy.call(self.hostctl, HOST + "StreamEnded", {"client_cert_sha256": fp, "graceful": graceful})

    def pin_requested(self, pairing_id: str, client_name: str, client_addr: str, pin: str, phone_fp: str):
        """推流进程收到官方 Moonlight 的 PIN 配对请求（hostctl.PinRequested）。组网服务拒绝时推流进程结束那次配对。"""
        r = self.proxy.call(self.hostctl, HOST + "PinRequested",
                            {"pairing_id": pairing_id, "client_name": client_name, "client_address": client_addr})
        if not r.get("code"):
            with self.lock:
                self.pairings[pairing_id] = (pin, phone_fp)

    def phone_launch(self, fp: str, addr: str, name: str) -> str:
        """iPhone 开流：TLS 校验、再 /launch，都问组网服务（没有放行码）。放行了就开始推，返回空；否则返回错误码。"""
        for launch in (False, True):
            r = self.proxy.call(self.hostctl, HOST + "AuthorizeStream",
                                {"client_cert_sha256": fp, "client_address": addr, "grant_token": "", "is_launch": launch})
            if not r.get("allowed"):
                return r.get("code") or "GRANT_INVALID"
        self.stream_started(fp, name, {"width": 1920, "height": 1080, "fps": 60, "bitrate_kbps": 20000}, r.get("display_index", 0))
        return ""

    def streams(self) -> list[str]:
        with self.lock:
            return sorted(self.streaming.values())

    def press_disconnect(self):
        r = self.proxy.call(self.ipc, IPC + "EndHostedSession")
        assert not r.get("code"), f"EndHostedSession 回了 {r}"

    def hold_kicked(self, on: bool):
        with self.lock:
            if on:
                self.held_kicks = []
                return
            held, self.held_kicks = self.held_kicks or [], None
            for fp in held:
                self.streaming.pop(fp, None)
        for fp in held:
            self.proxy.call(self.hostctl, HOST + "Kicked", {"client_cert_sha256": fp})
        if held:
            self.wait(lambda: self.banner is None, 5)  # 组网服务收到“已踢掉”才收提示条

    def hold_reports(self, on: bool, deliver: int | None = None):
        with self.lock:
            if on:
                self.held_reports = []
                return
            queued = self.held_reports or []
            if deliver is None:
                held, self.held_reports = queued, None
            else:
                held, self.held_reports = queued[:deliver], queued[deliver:]
        for r in held:
            self.proxy.call(self.ipc, IPC + "ReportBannerShown", r)
        if self.held_reports is not None:
            time.sleep(0.3)  # 还有攒着的：不会都有结果，给组网服务处理完发出的这几条留点时间
            return
        # 等连到这台电脑、还没结果的连接尝试都有了结果（放行后开流在另一个线程里）
        deadline = time.monotonic() + 10
        while any(a._decided is not None and not a._decided.is_set() for a in self.attempts):
            if time.monotonic() > deadline:
                break
            time.sleep(0.02)

    def restart_agent(self):
        """后台模式退出：WatchHost 流断开（组网服务据此判定提示条没了），提示条随进程消失；随即再订阅。"""
        self.proxy.cancel(self.agent_rid)
        with self.lock:
            self.banner = None
        time.sleep(0.3)  # 让组网服务先处理完断开，再看到新订阅
        self.agent_rid = self.proxy.watch(self.ipc, IPC + "WatchHost", {}, self._on_host)

    def crash_service(self):
        """组网服务崩溃后被系统拉起：屏幕前的人、后台模式、推流进程都还在，重新连上来。"""
        self.net.update(lambda: (setattr(self.node, "online", False), self.node.listen.clear()))
        self.svc.kill()
        self.svc.wait(10)
        self.net.wait_acked([n.token for n in self.net.nodes.values() if n.listen])
        self.wait(lambda: not self.streaming, 5)  # 推流进程发现指令流断了，断开全部客户端（F2）
        self._boot()
        if self.os == "win":
            self.start_host()
        self.start_session()

    def ui_opened(self) -> int:
        """组网服务打开主界面的次数：假构建每打开一次在数据目录的 ui-opened 里记一行（testnet_on.go uiOpenedFile）。"""
        f = self.dir / "ui-opened"
        return len(f.read_text(encoding="utf-8").splitlines()) if f.exists() else 0

    def restarts_requested(self) -> list[str]:
        """组网服务被要求自己重启的记录（托盘菜单「重启」、主人远程重启软件）：假构建不真退出，每次在数据目录的
        restart-requested 里记一行 reopen_ui（testnet_on.go）。"""
        f = self.dir / "restart-requested"
        return f.read_text(encoding="utf-8").splitlines() if f.exists() else []

    def apply_update(self) -> str:
        """设置页点“更新”（ipc.ApplyUpdate）。成功时假安装程序随即停掉组网服务（testnet_on.go fakeInstall），
        这里像真的安装程序那样等它退出、用同一个数据目录把新版本启动起来，后台模式和推流进程重新连上。返回错误码，成功为空。"""
        code = self.proxy.call(self.ipc, IPC + "ApplyUpdate", {}).get("code", "")
        if code:
            return code
        self.net.update(lambda: (setattr(self.node, "online", False), self.node.listen.clear()))
        self.svc.wait(10)
        self.net.wait_acked([n.token for n in self.net.nodes.values() if n.listen])
        self.wait(lambda: not self.streaming, 5)
        self._boot()
        if self.os == "win":
            self.start_host()
        self.start_session()
        return ""

    def banner_disconnect(self, timeout: float = 10) -> float:
        """后台模式：电脑前的人点提示条上的“断开”（ipc.EndHostedSession）。返回推流进程收到踢人指令（画面停止）用了几秒；
        再等提示条收起、控制端的连接尝试都看到“已断开”，用例接着读这些时不会读到半截。"""
        with self.lock:
            before = len(self.kicked)
        t0 = time.monotonic()
        self.press_disconnect()
        assert self.wait(lambda: len(self.kicked) > before, timeout), "点断开后推流进程没收到踢人指令"
        stopped = time.monotonic() - t0
        # 控制端的“已断开”由另一条流送达，不经这台电脑的锁通知，所以轮询
        deadline = time.monotonic() + timeout
        while not (self.banner is None and all(not a.connected and a._state.startswith("已断开")
                                               for a in self.attempts if a.session)):
            assert time.monotonic() < deadline, "点断开后提示条没收起，或控制端没看到会话结束"
            time.sleep(0.02)
        return stopped

    # 守护（R-009）：组网服务拉起的占位推流进程，进程号在数据目录的 host.pid（testnet_on.go hostPIDFile，守护处理完才写 / 删）
    def host_pid(self) -> int:
        try:
            return int(read_addr(self.dir / "host.pid"))
        except FileNotFoundError:
            return 0

    def kill_host(self):
        """让推流进程异常退出，等组网服务的守护记下这次退出（host.pid 被删）再返回：之后推进的时钟不会算进这次退出的时刻。"""
        pid = self.host_pid()
        assert pid, "推流进程本来就没在跑"
        os.kill(pid, signal.SIGTERM)  # Windows 上是 TerminateProcess
        assert poll(lambda: self.host_pid() != pid, 5), "组网服务没发现推流进程退出"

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
