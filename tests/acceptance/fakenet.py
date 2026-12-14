"""假组网服务器：验收测试里代替 Tailscale（specs/001-一体化远控/design.md「验收驱动层架构」）。

跑在驱动层进程里（两个线程），组网服务的测试构建（Go，build tag fakenet，src/svc/net/fakenet）连它：
- HTTP：组网状态（长轮询）、时钟、WhoIs、登录、登记监听端口；
- 路由端口：一台“电脑”连另一台的组网地址时经它转发，它按令牌认出拨号方，先给对端写一行 "FROM <组网地址>"。
  对端地址由这里写，不由拨号方自报，所以 WhoIs 认人的路径和真实组网一样不信消息内容。

只模拟用例用到的事：账号（每人一个）、电脑 / iPhone / 没装本软件的设备、分享（分享并接受后被分享人能看到那台电脑）、
在线离线、登录、时钟，以及每台电脑的操作系统状态（控制台有没有人登录、FileVault、电源）和睡眠：
组网服务回报防睡眠声明（/awake），空闲超过系统睡眠时间又没有声明的电脑会睡着、离线（R-016）；
防火墙（R-005、R-010）：组网服务把它要系统落实的入站规则回报上来（/firewall），reachable 按规则判断某个地址能不能连到某个端口；
直连 / 中继（R-008）：每台电脑看另一台的连接方式第一次看到时定下，之后只在它“重新检测”（/ping）时按此刻有没有被挡更新，
和 tailscaled 一样旧路径不会自己马上变。过期时间等用到时再加。
"""
from __future__ import annotations

import ipaddress
import json
import random
import secrets
import socket
import socketserver
import sys
import threading
import time
from dataclasses import dataclass, field
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

LONG_POLL_SECONDS = 20
# 系统默认多久不操作就睡眠：Win 11 接电源默认 30 分钟（Mac 默认 1 小时以内），取短的
SLEEP_AFTER_SECONDS = 30 * 60
RELAY = "东京"  # 假中继区域名


@dataclass
class Node:
    token: str
    id: str
    name: str
    owner: str               # 组网账号（人）
    os: str                  # win / mac / ios / linux
    addr: str                # 组网地址 100.64.x.y
    logged_in: bool = True
    online: bool = False      # 组网服务起来、开了设备间协议端口才算上线（tailscaled 内嵌在组网服务里）
    listen: dict[int, int] = field(default_factory=dict)  # 组网端口 → 本机回环端口
    offered: set[str] = field(default_factory=set)         # 分享给了谁、对方还没接受
    shared_to: set[str] = field(default_factory=set)       # 分享给了谁且对方已接受
    direct_blocked: bool = False  # 这台电脑的直连被挡（UDP 41641 不通），别人连它只能中继
    console_user: bool = True   # 屏幕前有人登录（重启后为假，直到 log_in）
    locked: bool = False        # 锁屏（R-012 例外）
    filevault: bool = False
    on_power: bool = True
    awake: bool = False         # 组网服务有没有声明防睡眠（它自己回报，驱动不设）
    edition: str = "pro"        # Windows 的版本：pro / home（R-010 矩阵），Mac 不看
    firewall: dict = field(default_factory=dict)  # 组网服务回报的入站规则（它自己回报，驱动不设）
    asleep: bool = False
    down: bool = False          # 断网中（Fleet.change_network、go_offline）：它连不出去，别人也连不上它
    key_expiry: float | None = None  # 本机组网登录（节点密钥）过期时刻，和 now 同一个时间轴；None = 关了过期（R-013）

    def user_id(self) -> str:
        return "u-" + self.owner

    def edition_id(self) -> str:
        """guard 的系统版本类别：mac / win_pro / win_home。"""
        return "mac" if self.os == "mac" else "win_" + self.edition


class FakeNet:
    def __init__(self):
        self._cond = threading.Condition()
        self.version = 0
        self.now = 0.0               # 从 2026-12-08 00:00 UTC 起的秒数（src/svc/net/net.go Epoch）
        self.nodes: dict[str, Node] = {}
        self.acks: dict[str, int] = {}
        self.links: dict[tuple[str, str], bool] = {}  # （看的电脑, 被看的电脑）→ 看到的是不是直连
        self.jitter = False  # 为真时 ping 的延迟带随机起伏（只给 tools/dev/fake_pair.py 看曲线用）
        self.conns: list[tuple[str, str, socket.socket, socket.socket]] = []  # （拨号方令牌，目标令牌，两头的套接字）
        self.later: list[tuple[float, object]] = []  # （假时钟时刻，到点在锁里执行的函数）：断网多久后恢复
        self.auto_login: float | None = None  # 有值时调 /login 后这么多秒自动完成登录（验收测试不用，由驱动完成）
        self._http = _QuietServer(("127.0.0.1", 0), _handler(self))
        self._router = _Router(("127.0.0.1", 0), _RouterHandler)
        self._router.net = self
        for target in (self._http.serve_forever, self._router.serve_forever):
            threading.Thread(target=target, daemon=True).start()
        self.base = f"http://127.0.0.1:{self._http.server_address[1]}"
        self.router = f"127.0.0.1:{self._router.server_address[1]}"

    def close(self):
        self._http.shutdown()
        self._router.shutdown()

    # ---- 驱动层用 ----

    def add(self, name: str, owner: str, os: str, logged_in: bool = True, online: bool = False) -> Node:
        """online：iPhone、没装本软件的设备直接在线；装了本软件的电脑等组网服务起来才在线。"""
        with self._cond:
            i = len(self.nodes) + 1
            n = Node(token=f"t{i}-{secrets.token_hex(8)}", id=f"n{i}", name=name, owner=owner, os=os,
                     addr=f"100.64.0.{i}", logged_in=logged_in, online=online)
            self.nodes[n.token] = n
            self._bump()
            return n

    def update(self, fn):
        """在锁里改状态（上下线、分享……），改完通知所有长轮询。"""
        with self._cond:
            fn()
            self._bump()

    def advance(self, seconds: float):
        """推进时钟。途中到点的事（断网恢复）按先后执行，每件事都以它那一刻的时间发一版状态。"""
        with self._cond:
            end = self.now + seconds
            for at, fn in sorted((x for x in self.later if x[0] <= end), key=lambda x: x[0]):
                self.later.remove((at, fn))
                self.now = max(self.now, at)
                fn()
                self._bump()
            self.now = end
            self._bump()

    def cut(self, n: Node):
        """断网：这台电脑下线，经过它的连接全部剪断（两头都会读到连接被关），之后谁也连不上它、它也连不出去。"""
        with self._cond:
            n.online, n.down = False, True
            mine = [c for c in self.conns if n.token in (c[0], c[1])]
            self.conns = [c for c in self.conns if c not in mine]
            self._bump()
        for _, _, a, b in mine:
            for s in (a, b):
                try:
                    s.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass

    def restore_after(self, n: Node, seconds: float):
        """假时钟再走 seconds 秒时这台电脑重新上线（组网地址不变：换 Wi-Fi、热点只换底下的物理地址）。"""
        with self._cond:
            self.later.append((self.now + seconds, lambda: (setattr(n, "online", True), setattr(n, "down", False))))

    def idle(self, n: Node, seconds: float, on_power: bool):
        """这台电脑没人操作 seconds 秒：先切电源（等所有电脑应用完，防睡眠声明跟上），
        再看它会不会睡着——超过系统睡眠时间又没有防睡眠声明就睡着、离线；最后推进时钟。"""
        self.update(lambda: setattr(n, "on_power", on_power))
        self.wait_acked([o.token for o in self.nodes.values() if o.listen])
        with self._cond:
            if seconds >= SLEEP_AFTER_SECONDS and not n.awake:
                n.asleep, n.online = True, False
                self._bump()
        self.advance(seconds)

    def wait_acked(self, tokens: list[str], timeout: float = 10) -> bool:
        """等这些电脑都应用了当前版本（含到点的计时器）。"""
        deadline = time.monotonic() + timeout
        with self._cond:
            want = self.version
            while not all(self.acks.get(t, -1) >= want for t in tokens):
                left = deadline - time.monotonic()
                if left <= 0:
                    return False
                self._cond.wait(left)
        return True

    def _bump(self):
        self.version += 1
        self._cond.notify_all()

    # ---- 组网服务用（HTTP 处理里调用） ----

    def visible(self, viewer: Node, other: Node) -> bool:
        if other is viewer or not viewer.logged_in or not other.logged_in:
            return False
        # 分享是双向可见的：被分享人看得到分享出来的电脑；那台电脑也看得到被分享人的节点（tailscaled 的 ShareeNode），
        # 否则它连 WhoIs 都认不出来请求控制的人（实验 E8 待在真账号上确认）
        return (other.owner == viewer.owner or viewer.owner in other.shared_to
                or other.owner in viewer.shared_to)

    def can_direct(self, a: Node, b: Node) -> bool:
        return not (a.direct_blocked or b.direct_blocked)

    def state(self, n: Node) -> dict:
        def node(o: Node) -> dict:
            direct = self.links.setdefault((n.id, o.id), self.can_direct(n, o)) if o is not n else True
            return {"id": o.id, "name": o.name, "user_id": o.user_id(), "user_name": o.owner, "addr": o.addr,
                    "os": o.os, "online": o.online, "shared": n.owner in o.shared_to,
                    "sharee": o.owner != n.owner and o.owner in n.shared_to, "direct": direct, "relay": RELAY}
        return {"version": self.version, "now": self.now, "logged_in": n.logged_in,
                "system": {"console_user": n.console_user, "locked": n.locked, "filevault": n.filevault, "on_power": n.on_power,
                           "edition": n.edition_id()},
                "login_name": f"{n.owner}@example.com" if n.logged_in else "",
                "self": node(n) if n.logged_in else {}, "key_expiry": n.key_expiry if n.logged_in else None,
                "peers": [node(o) for o in self.nodes.values() if self.visible(n, o)]}

    def reachable(self, n: Node, port: int, src: str, proto: str = "TCP") -> bool:
        """从地址 src 能不能连到 n 的某个端口：按 n 的组网服务回报的规则，有一条放行就能连。
        兜底端口还要系统远程桌面服务开着（规则在、服务没开也连不上）。没回报过规则的电脑什么都连不上。"""
        with self._cond:
            fw = n.firewall
            for r in fw.get("rules", []):
                if r["proto"] != proto or port not in r["ports"]:
                    continue
                if r["name"] == "meridiandesk-fallback-tcp" and not fw.get("service"):
                    continue
                if any(ipaddress.ip_address(src) in ipaddress.ip_network(f, strict=False) for f in r["from"]):
                    return True
            return False

    def by_addr(self, addr: str) -> Node | None:
        return next((o for o in self.nodes.values() if o.addr == addr), None)


class _QuietServer(ThreadingHTTPServer):
    """组网服务被结束（重启、崩溃、假安装程序换版本）时，它挂着的长轮询被对方重置，这是预期的，不打堆栈。"""

    def handle_error(self, request, client_address):
        if not isinstance(sys.exc_info()[1], ConnectionError):
            super().handle_error(request, client_address)


def _handler(net: FakeNet):
    class H(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def _reply(self, code: int, body=None):
            b = json.dumps(body if body is not None else {}).encode()
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(b)))
            self.end_headers()
            self.wfile.write(b)

        def _me(self) -> Node | None:
            return net.nodes.get(self.headers.get("X-Fakenet-Token", ""))

        def do_GET(self):
            u = urlparse(self.path)
            q = parse_qs(u.query)
            if u.path == "/info":
                return self._reply(200, {"router": net.router})
            me = self._me()
            if me is None:
                return self._reply(403, {"error": "令牌不对"})
            if u.path == "/state":
                since = int(q.get("since", ["-1"])[0])
                with net._cond:
                    net._cond.wait_for(lambda: net.version != since, LONG_POLL_SECONDS)
                    return self._reply(200, net.state(me))
            if u.path == "/whois":
                with net._cond:
                    o = net.by_addr(q.get("addr", [""])[0])
                    if o is None or not (o is me or net.visible(me, o)):
                        return self._reply(404, {"error": "不认识"})
                    return self._reply(200, {"user_id": o.user_id(), "user_name": o.owner, "user_login": f"{o.owner}@example.com",
                                             "node_id": o.id, "node_name": o.name})
            self._reply(404)

        def do_POST(self):
            me = self._me()
            if me is None:
                return self._reply(403, {"error": "令牌不对"})
            body = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"{}")
            if self.path == "/ack":
                with net._cond:
                    net.acks[me.token] = max(net.acks.get(me.token, -1), body["version"])
                    net._cond.notify_all()
                return self._reply(200)
            if self.path == "/awake":  # 不 bump：只是记下，免得组网服务应用状态时回报又触发下一轮
                with net._cond:
                    me.awake = bool(body.get("on"))
                return self._reply(200)
            if self.path == "/firewall":  # 不 bump，同 /awake
                with net._cond:
                    me.firewall = body
                return self._reply(200)
            if self.path == "/listen":
                with net._cond:
                    me.listen[body["port"]] = body["local"]
                    if body["port"] == 47910 and not me.asleep:
                        me.online = True
                        net._bump()
                return self._reply(200)
            if self.path == "/ping":  # “重新检测”：按此刻有没有被挡定下连接方式，记进之后下发的状态
                with net._cond:
                    o = net.by_addr(body.get("addr", ""))
                    if o is None or not o.online or not net.visible(me, o):
                        return self._reply(404, {"error": "ping 不通"})
                    direct = net.can_direct(me, o)
                    if net.links.get((me.id, o.id)) != direct:  # 定时测延迟（fake_pair）每 5 秒一次：没变就不让大家重新应用
                        net.links[(me.id, o.id)] = direct
                        net._bump()
                base = 12 if direct else 85
                # 看界面时（fake_pair）延迟带点起伏，检查器的曲线才看得出形状；验收测试要固定值
                ms = base + random.randint(0, base * 2 // 5) if net.jitter else base
                return self._reply(200, {"direct": direct, "relay": RELAY, "latency_ms": ms})
            if self.path == "/rename":  # 改机器名（R-027）：大家的网络图里这台的名字跟着变
                with net._cond:
                    me.name = body["name"]
                    net._bump()
                return self._reply(200)
            if self.path == "/logout":  # 退出组网登录（R-042）：这台变成没登录，大家的列表里它下线
                net.update(lambda: setattr(me, "logged_in", False))
                return self._reply(200)
            if self.path == "/login":
                if net.auto_login is not None:  # 只给 tools/dev/fake_pair.py 试界面用：假浏览器过几秒自己完成授权
                    threading.Timer(net.auto_login, lambda: net.update(lambda: setattr(me, "logged_in", True))).start()
                return self._reply(200, {"url": f"https://login.fakenet.test/a/{me.token}"})
            self._reply(404)

    return H


class _Router(socketserver.ThreadingTCPServer):
    daemon_threads = True
    allow_reuse_address = True
    net: FakeNet

    def handle_error(self, request, client_address):
        # 连接被对端（被测试杀掉的组网服务、退出中的测试进程）断掉是常事，不打印：解释器退出时守护线程
        # 往 stderr 打堆栈会让整个测试进程崩在收尾（满载跑全套时见过一次 Fatal Python error）。其他异常照常打印
        if not isinstance(sys.exc_info()[1], OSError):
            super().handle_error(request, client_address)


class _RouterHandler(socketserver.StreamRequestHandler):
    def handle(self):
        net: FakeNet = self.server.net
        parts = self.rfile.readline().decode().split()
        if len(parts) != 4 or parts[0] != "DIAL":
            return
        _, token, addr, port = parts
        with net._cond:
            src, dst = net.nodes.get(token), net.by_addr(addr)
            ok = src is not None and dst is not None and not src.down and dst.online and net.visible(src, dst)
            local = dst.listen.get(int(port)) if ok else None
        if local is None:
            self.wfile.write(b"ERR unreachable\n")
            return
        try:
            out = socket.create_connection(("127.0.0.1", local), timeout=5)
        except OSError:
            self.wfile.write(b"ERR refused\n")
            return
        out.settimeout(None)
        with net._cond:
            entry = (src.token, dst.token, self.connection, out)
            net.conns.append(entry)
        try:
            out.sendall(f"FROM {src.addr}\n".encode())
            self.wfile.write(b"OK\n")
            self.wfile.flush()
        except OSError:
            # 两头有一头刚被测试杀掉（T-C4-2 杀组网服务）：这条转发没用了，安静收掉，不往测试输出里打堆栈
            out.close()
            return
        _splice(self.connection, out, self.rfile)
        with net._cond:
            if entry in net.conns:
                net.conns.remove(entry)


def _splice(a: socket.socket, b: socket.socket, a_reader):
    """双向转发，直到一边关闭。a 已经被 a_reader 读过一行，缓冲里可能还有剩下的字节。"""
    def copy(src_read, dst: socket.socket):
        try:
            while True:
                data = src_read(65536)
                if not data:
                    break
                dst.sendall(data)
        except OSError:
            pass
        finally:
            for s in (dst,):
                try:
                    s.shutdown(socket.SHUT_WR)
                except OSError:
                    pass

    t = threading.Thread(target=copy, args=(b.recv, a), daemon=True)
    t.start()
    copy(a_reader.read1, b)
    t.join()
    b.close()
