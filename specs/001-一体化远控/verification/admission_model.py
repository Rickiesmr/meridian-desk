"""第 4 步：被控端准入状态机的穷举模型检查（specs/001-一体化远控/design.md「状态图」「请求控制和放行」）。

为什么不用 TLA+：本机没装 tla2tools.jar；这里用同样的做法——显式状态 + 广度优先穷举所有可达状态，
每个状态检查规则，违反时打印从初始状态出发的最短路径（业务语言）。

模型的参与者（规模按第 4 步要求压小）：
  - 两个请求者：X（被分享人，要问）、O（本人，不用问），每人最多请求 2 次；
  - 被控端组网服务（准入，单一写入者：一个协程串行处理事件，所以每个事件是一个不可分割的步骤）；
  - 后台模式（提示条，经消息队列收“显示 / 收起”，异步回报）；
  - 推流进程（Sunshine，收“踢掉”指令是异步的）；
  - 环境：电脑前的人（允许 / 拒绝 / 不理）、各种 60 秒和 2 秒计时器到点；外加一次故障（--fault= 选一种）：
    断网、后台模式退出（再起）、收回 X 的分享、关「允许被控」（再开）、组网服务崩溃重启、消息重复送达、
    锁屏（再解锁，后台模式还在）、注销到登录界面（再登录，后台模式随登录重新起来）。
    锁屏和登录界面是 R-012 已接受的例外（D-16）：组网服务判定为例外时不等提示条，回到普通桌面后要补出。
消息（给控制端的流、给后台模式的队列、给推流进程的指令、提示条回报）都按先进先出、可延迟送达建模。
一条命令跑全部检查：python run_all.py（见同目录）。

修复开关 FIX_*：先全关跑出反例，再逐个打开，记录每个修复解决了哪条规则。用法：
  python admission_model.py            # 按当前设计（全部修复打开）检查
  python admission_model.py --no-fix   # 关掉全部修复，看原设计的反例
  python admission_model.py --fix=F2   # 只打开列出的修复
  python admission_model.py --mutate   # 故意改坏一处（允许后不等提示条），确认检查会报错
"""
from __future__ import annotations

import sys
from array import array
from collections import deque

ARGS = set(sys.argv[1:])
ALL_FIX = "--no-fix" not in ARGS
_ONLY = next((a.split("=", 1)[1].split(",") for a in ARGS if a.startswith("--fix=")), None)  # 只打开列出的修复，如 --fix=F2,F4


def _fix(name):
    return name in _ONLY if _ONLY is not None else ALL_FIX


# F1：会话结束先等推流进程确认踢掉，再收提示条、再放下一个人（否则会有“画面还在推，提示条已收”和两路画面同时在推）
FIX_KICK_ACK = _fix("F1")
# F2：组网服务重启后、推流进程和它的控制通道断开时，推流进程立刻断开所有客户端（否则重启后有没人知道、没有提示条的画面）
FIX_CRASH_KICK = _fix("F2")
# F4：每次“显示提示条”带一个编号，回报带回同一个编号，组网服务只认当前这次的回报
#     （否则后台模式退出前发出的旧回报，会被当成新一次提示条已经显示）
FIX_REPORT_SEQ = _fix("F4")
# F5（K-05）：回到普通桌面时组网服务重发提示条，并限时（解锁 1 秒、刚登录 3 秒）等回报，没回报就结束
#     （否则从登录界面登录后，新起的后台模式不知道有人在控制，画面在推、屏幕上没有提示条）
FIX_RESTORE = _fix("F5")
MUTATE = "--mutate" in ARGS  # 允许之后不等提示条回报就放行

PEOPLE = ("X", "O")
TRIES = int(next((a.split("=", 1)[1] for a in ARGS if a.startswith("--tries=")), "2"))  # 每人最多请求几次
# 一次运行里最多出几次故障（断网、后台模式退出、收回分享、关允许被控、组网服务崩溃各算一次）。
# 1 次故障时状态数在几十万量级、一分钟内跑完；--faults=2 要跑很久，放在发布前的完整检查里。
FAULTS = int(next((a.split("=", 1)[1] for a in ARGS if a.startswith("--faults=")), "1"))


# 只允许某一种故障（--fault=crash 等）。故障最多 1 次时，五种分开各跑一遍与一起跑覆盖完全相同，
# 但每份的状态数小得多、能并行（run_all.py 就是这样跑的）。
FAULT_KINDS = ("drop", "agent_die", "revoke", "off", "crash", "dup", "lock", "logout", "toggle")
ONLY_FAULT = next((a.split("=", 1)[1] for a in ARGS if a.startswith("--fault=")), None)


# 每条消息通道（给后台模式的、给每个控制端的、提示条回报、踢人指令）最多同时积几条还没处理的消息。
# 超过时不再展开“新发起”的事件（请求、取消、计时器、故障、电脑前的人的操作），等于假设对方在积到这么多之前会处理掉；
# “处理一条消息”的步骤不受限制，所以通道总能排空，界限本身不会造成假的卡死。不设这个界限，状态数上千万，跑不完。
MAXQ = int(next((a.split("=", 1)[1] for a in ARGS if a.startswith("--maxq=")), "2"))


def fault_ok(env, name):
    kind = name[0] if isinstance(name, tuple) else name
    if ONLY_FAULT is not None and kind != ONLY_FAULT:
        return False
    return name not in env and sum(1 for e in env if e not in ("on", "unlock")) < FAULTS

# ---------- 状态 ----------
# host: (mode, cur, queue, grant, allow, revoked, always, how, kick_q, agent_q, reports, ended_pending, seq, exc, restore)
#   exc：组网服务判定控制台在例外里（锁屏 / 登录界面）；restore：回到普通桌面后在限时等提示条补出（F5）
#   mode: idle / asking / banner / session / grace / closing（F1：等推流进程确认踢掉）
# agent: (alive, banner)；banner 是 (人, 显示编号) 或 None
# sun: real（正在推流的人的集合）, ctl_up（推流进程和组网服务的控制通道是否连着）
# clients: 每人 (st, tries, inbox)；st: idle / wait / allowed / stream / recon / done
# env: 已经用掉的一次性环境事件


def initial():
    host = ("idle", None, (), "none", True, frozenset(), frozenset(), None, (), (), (), frozenset(), 0, False, False)
    agent = (True, None)
    sun = (frozenset(), True)
    clients = tuple((p, "idle", TRIES, ()) for p in PEOPLE)
    env = frozenset()
    return (host, agent, sun, clients, env)


def cl_get(clients, p):
    for c in clients:
        if c[0] == p:
            return c
    raise KeyError(p)


def cl_set(clients, p, **kw):
    out = []
    for c in clients:
        if c[0] == p:
            d = {"st": c[1], "tries": c[2], "inbox": c[3]}
            d.update(kw)
            c = (p, d["st"], d["tries"], d["inbox"])
        out.append(c)
    return tuple(out)


def send(clients, p, msg):
    c = cl_get(clients, p)
    return cl_set(clients, p, inbox=c[3] + (msg,))


class H:
    """可变的工作副本，一个事件里改完再冻结回元组。"""

    def __init__(self, s):
        host, agent, sun, clients, env = s
        (self.mode, self.cur, self.queue, self.grant, self.allow, self.revoked, self.always, self.how,
         self.kick_q, self.agent_q, self.reports, self.streamended, self.seq, self.exc, self.restore) = host
        self.alive, self.banner = agent
        self.real, self.ctl_up = sun
        self.clients = clients
        self.env = env
        self.violations = []

    def freeze(self):
        # 编号只关心“是不是当前这一次”：当前的记成 1，旧的都记成 0，否则编号一直涨、状态数爆炸
        def c(k):
            return 1 if k == self.seq else 0
        self.agent_q = tuple(("show", m[1], c(m[2])) if m[0] == "show" else m for m in self.agent_q)
        self.reports = tuple((p, c(k)) for (p, k) in self.reports)
        if self.banner:
            self.banner = (self.banner[0], c(self.banner[1]))
        self.seq = 1 if self.seq else 0
        host = (self.mode, self.cur, self.queue, self.grant, self.allow, self.revoked, self.always, self.how,
                self.kick_q, self.agent_q, self.reports, self.streamended, self.seq, self.exc, self.restore)
        return (host, (self.alive, self.banner), (self.real, self.ctl_up), self.clients, self.env)

    # ---- 组网服务内部动作（设计里的规则） ----
    def needs_ask(self, p):
        return p == "X" and p not in self.always

    def refuse(self, p, code):
        if code == "BUSY" and self.mode not in ("session", "grace"):
            self.violations.append(f"R-006-4 回了 BUSY，但这时没有会话（状态 {self.mode}）")
        self.clients = send(self.clients, p, ("refused", code))

    def start_next(self):
        """队首开始：要问的进“询问中”，不用问的进“等提示条”。"""
        if not self.queue:
            self.mode, self.cur, self.how = "idle", None, None
            return
        h = self.queue[0]
        if self.needs_ask(h):
            self.mode, self.cur = "asking", None
        else:
            self.queue = self.queue[1:]
            self.mode, self.cur = "banner", h
            self.how = "always" if h == "X" else "own"
            self.show(h)
            if MUTATE or self.exc:
                self.to_session()  # 例外里画不出提示条：判定为例外，不等回报（design.md「提示条判定规则」第 1 条）

    def show(self, p):
        self.seq += 1
        self.agent_q += (("show", p, self.seq),)

    def banner_p(self):
        return self.banner[0] if self.banner else None

    def to_session(self):
        self.mode, self.grant = "session", "unused"
        self.clients = send(self.clients, self.cur, ("allowed",))
        for q in self.queue:
            self.refuse(q, "BUSY")
        self.queue = ()

    def end(self, code):
        """结束当前的“等提示条 / 会话 / 宽限”。"""
        p = self.cur
        if p is None:
            return
        self.restore = False
        if self.mode == "banner":
            self.clients = send(self.clients, p, ("refused", code))
        else:
            self.clients = send(self.clients, p, ("ended", code))
        self.grant = "none"
        self.kick_q += (p,)
        if FIX_KICK_ACK and self.mode in ("session", "grace"):
            # 先等推流进程确认踢掉，再收提示条、放下一个
            self.mode = "closing"
            return
        self.agent_q += (("hide",),)
        self.cur = None
        self.start_next()

    def request(self, p):
        if not self.allow:
            self.refuse(p, "NOT_OPEN")
        elif self.mode in ("session", "grace", "closing"):
            if self.mode == "closing":
                self.clients = send(self.clients, p, ("refused", "BUSY_CLOSING"))
            else:
                self.refuse(p, "BUSY")
        elif p in self.queue or self.cur == p:
            pass  # 同一人同时只有一个待处理请求（重复送达只处理一次）
        else:
            self.queue += (p,)
            if self.mode == "idle":
                self.start_next()

    def authorize(self, p, with_grant):
        """hostctl.AuthorizeStream：开流（带放行码）或重连（会话内不带）。"""
        if self.mode in ("session", "grace") and self.cur == p:
            if with_grant and self.grant == "unused":
                self.grant = "used"
                return True
            if not with_grant and self.grant == "used":
                return True
        return False


def cut_streams(h: H, ps):
    """推流进程断开这些人的画面：控制端看到画面断了，进入重连（重连能不能成由组网服务判）。"""
    h.real = h.real - set(ps)
    for p in ps:
        if cl_get(h.clients, p)[1] == "stream":
            h.clients = cl_set(h.clients, p, st="recon")


def quiescent(h: H):
    """没有在途消息的状态：异步规则在这里检查。"""
    if h.kick_q or h.agent_q or h.reports or h.streamended:
        return False
    return all(not c[3] for c in h.clients)


def check(h: H):
    v = list(h.violations)
    # INV1（R-006 第 4 条）：同一时间最多一路画面
    if len(h.real) > 1:
        v.append(f"R-006-4 同时有两路画面在推：{sorted(h.real)}")
    # INV2（R-012、单向门 U-4、D-16）：在推流的人，屏幕上一定有写着他的提示条；
    # 唯一例外是提示条刚消失、组网服务已经决定踢掉他、踢的指令还在路上（D-16 允许的 1 秒内收尾）
    # 例外：控制台在锁屏 / 登录界面时画不出提示条（R-012 已接受，D-16）；回到普通桌面后、补出限时内也算（D-16 的 1 秒 / 3 秒）
    for p in h.real:
        if h.exc or h.restore:
            continue
        if h.banner_p() != p and p not in h.kick_q:
            v.append(f"U-4 {p} 的画面在推，但提示条是 {h.banner_p() or '没有'}，也没在踢他")
    # INV3（R-006 第 2、3 条）：被分享人 X 在推流，一定是电脑前的人允许过或总是允许
    if "X" in h.real and h.how not in ("asked", "always") and h.mode in ("session", "grace"):
        v.append(f"R-006-2 X 没经允许就在推流（how={h.how}）")
    if quiescent(h):
        # INV4（R-006 第 5 条）：收回分享后 X 不在推、不是当前会话、不在队列
        if "X" in h.revoked and ("X" in h.real or h.cur == "X" or "X" in h.queue):
            v.append("R-006-5 收回分享后 X 还在")
        # INV5（R-003）：关了允许被控，没有会话、没有画面
        if not h.allow and (h.real or h.mode != "idle"):
            v.append(f"R-003 关了允许被控，还有会话或画面（{h.mode}，{sorted(h.real)}）")
        # INV6：没有在途消息时，控制端以为在推流，被控端就真在推（两边看法一致）
        for (p, st, _, _) in h.clients:
            if st == "stream" and p not in h.real:
                v.append(f"一致性：{p} 以为在推流，推流进程里没有")
        # INV7：提示条显示的人一定是当前会话或等提示条的人
        if h.banner is not None and h.banner_p() != h.cur:
            v.append(f"U-4 屏幕上留着 {h.banner_p()} 的提示条，但当前是 {h.cur or '没人'}")
    return v


def events(s):
    """列出从状态 s 能发生的每一个事件：(业务语言描述, 新状态, 违规列表)。"""
    out = []

    def emit(desc, fn, consumer=False):
        h = H(s)
        if fn(h) is False:
            return
        if not consumer and (len(h.agent_q) > MAXQ or len(h.reports) > MAXQ or len(h.kick_q) > MAXQ
                or any(len(c[3]) > MAXQ for c in h.clients)):
            return
        out.append((desc, h.freeze(), check(h)))

    host, agent, sun, clients, env = s
    mode = host[0]

    # ---- 控制端 ----
    for (p, st, tries, inbox) in clients:
        if st in ("idle", "done") and tries > 0 and p not in host[5]:
            def f(h, p=p, tries=tries):
                h.clients = cl_set(h.clients, p, st="wait", tries=tries - 1)
                h.request(p)
            emit(f"{p} 请求控制", f)
        if st == "wait":
            def f(h, p=p):
                h.clients = cl_set(h.clients, p, st="done")
                if p in h.queue:
                    was_head = h.queue[0] == p
                    h.queue = tuple(q for q in h.queue if q != p)
                    if h.mode == "asking" and was_head:
                        h.start_next()
                elif h.mode == "banner" and h.cur == p:
                    h.end("CANCELED")
            emit(f"{p} 取消请求", f)
        if st == "allowed":
            def f(h, p=p):
                if h.authorize(p, True):
                    h.real = h.real | {p}
                    h.clients = cl_set(h.clients, p, st="stream")
                else:
                    h.clients = cl_set(h.clients, p, st="done")
            emit(f"{p} 带放行码开流", f)
        if st == "stream" and fault_ok(env, ("drop", p)):
            def f(h, p=p):
                h.env = h.env | {("drop", p)}
                h.real = h.real - {p}
                h.streamended = h.streamended | {p}
                h.clients = cl_set(h.clients, p, st="recon")
            emit(f"{p} 的网络断了", f)
        if st == "recon":
            def f(h, p=p):
                if h.authorize(p, False):
                    h.real = h.real | {p}
                    h.mode = "session"
                    h.clients = cl_set(h.clients, p, st="stream")
                else:
                    return False
            emit(f"{p} 重连成功", f)

            def f(h, p=p):
                h.clients = cl_set(h.clients, p, st="done")
                if h.cur == p and h.mode in ("session", "grace"):
                    h.end("RECONNECT_TIMEOUT")
            emit(f"{p} 60 秒没重连上，放弃", f)
        if st == "stream":
            def f(h, p=p):
                h.clients = cl_set(h.clients, p, st="done")
                h.real = h.real - {p}
                if h.cur == p and h.mode in ("session", "grace"):
                    h.end("ENDED_BY_CONTROLLER")
            emit(f"{p} 点断开", f)
        if inbox:
            def f(h, p=p, st=st, inbox=inbox):
                msg, rest = inbox[0], inbox[1:]
                h.clients = cl_set(h.clients, p, inbox=rest)
                if msg[0] == "allowed" and st == "wait":
                    h.clients = cl_set(h.clients, p, st="allowed")
                elif msg[0] in ("refused", "ended") and st in ("wait", "allowed", "stream", "recon"):
                    h.clients = cl_set(h.clients, p, st="done")
            emit(f"{p} 收到 {inbox[0]}", f, True)

    # ---- 电脑前的人 ----
    if mode == "asking":
        head = host[2][0]
        for always in (False, True):
            def f(h, always=always, head=head):
                if always:
                    h.always = h.always | {head}
                h.queue = h.queue[1:]
                h.mode, h.cur, h.how = "banner", head, "asked"
                h.show(head)
                if MUTATE or h.exc:
                    h.to_session()
            emit(f"电脑前的人允许 {head}" + ("（勾总是允许）" if always else ""), f)
        for code in ("DENIED", "NO_ANSWER"):
            def f(h, code=code, head=head):
                h.clients = send(h.clients, head, ("refused", code))
                h.queue = h.queue[1:]
                h.start_next()
            emit(f"{head} 被{'拒绝' if code == 'DENIED' else '60 秒无人响应'}", f)
    if mode == "banner":
        # 提示条已弹出、回报还没到时点了断开：这次请求作拒绝处理（一致性检查一般 6）
        emit("电脑前的人在回报前点了提示条上的断开", lambda h: h.end("DENIED"))
    if mode in ("session", "grace"):
        emit("电脑前的人点提示条上的断开", lambda h: h.end("ENDED_BY_HOST"))

    # ---- 计时器 ----
    if mode == "banner":
        emit("2 秒内没收到提示条回报", lambda h: h.end("BANNER_FAILED"))
    if mode == "session" and host[3] == "unused":
        emit("放行码 60 秒没被用", lambda h: h.end("GRANT_INVALID"))
    if mode == "grace":
        emit("重连宽限 60 秒到", lambda h: h.end("RECONNECT_TIMEOUT"))
    if host[14] and mode in ("session", "grace"):
        emit("回到普通桌面后提示条没在限时内补出", lambda h: h.end("BANNER_FAILED"))

    # ---- 推流进程 ----
    if host[11]:
        for p in sorted(host[11]):
            def f(h, p=p):
                h.streamended = h.streamended - {p}
                if h.cur == p and h.mode == "session" and p not in h.real:
                    h.mode = "grace"
            emit(f"推流进程报告 {p} 断开（开始宽限）", f, True)
    if host[8] and sun[1]:
        def f(h):
            p, h.kick_q = h.kick_q[0], h.kick_q[1:]
            cut_streams(h, [p])
            if FIX_KICK_ACK and h.mode == "closing" and h.cur == p:
                h.agent_q += (("hide",),)
                h.cur = None
                h.start_next()
        emit(f"推流进程踢掉 {host[8][0]}", f, True)

    # ---- 后台模式 ----
    if host[9]:
        def f(h):
            m, h.agent_q = h.agent_q[0], h.agent_q[1:]
            if m[0] == "show":
                if h.alive:
                    h.banner = (m[1], m[2])
                    h.reports += ((m[1], m[2]),)
            else:
                h.banner = None
        emit(f"后台模式处理 {host[9][0]}", f, True)
    if host[10]:
        def f(h):
            (p, k), h.reports = h.reports[0], h.reports[1:]
            if h.mode == "banner" and h.cur == p and (k == h.seq or not FIX_REPORT_SEQ):
                h.to_session()
            elif h.restore and h.mode in ("session", "grace") and h.cur == p and k == h.seq:
                h.restore = False  # 补出了
        emit(f"组网服务收到提示条回报（{host[10][0]}）", f, True)
    if agent[0] and fault_ok(env, "agent_die"):
        def f(h):
            h.env = h.env | {"agent_die"}
            h.alive, h.banner = False, None
            if h.mode in ("banner", "session", "grace") and not h.exc:
                h.end("BANNER_FAILED")
        emit("后台模式退出（提示条消失）", f)
    if not agent[0]:
        def f(h):
            h.alive = True
        emit("后台模式重新启动", f)

    # ---- 重复送达（幂等检查：同一条消息到两次，结果必须和到一次一样） ----
    for (p, st, tries, inbox) in clients:
        if st == "wait" and fault_ok(env, ("dup", "req")):
            def f(h, p=p):
                h.env = h.env | {("dup", "req")}
                h.request(p)
            emit(f"{p} 的请求重复送达一次", f)
    if host[10] and fault_ok(env, ("dup", "report")):
        def f(h):
            h.env = h.env | {("dup", "report")}
            h.reports = (h.reports[0],) + h.reports
        emit("提示条回报重复送达一次", f)
    if host[8] and fault_ok(env, ("dup", "kick")):
        def f(h):
            h.env = h.env | {("dup", "kick")}
            h.kick_q = (h.kick_q[0],) + h.kick_q
        emit("踢人指令重复送达一次", f)

    # ---- 环境 ----
    if fault_ok(env, "revoke"):
        def f(h):
            h.env = h.env | {"revoke"}
            h.revoked = h.revoked | {"X"}
            h.always = h.always - {"X"}
            if h.cur == "X" and h.mode in ("banner", "session", "grace"):
                h.end("SHARE_REVOKED")
            if "X" in h.queue:
                was_head = h.queue[0] == "X"
                h.queue = tuple(q for q in h.queue if q != "X")
                if h.mode == "asking" and was_head:
                    h.start_next()
            h.clients = send(h.clients, "X", ("ended", "SHARE_REVOKED"))  # 目标从 X 的组网状态里消失
        emit("主人收回给 X 的分享", f)
    if fault_ok(env, "toggle"):
        # K-06：主人在分享管理里开 / 关 X 的总是允许（admission.AlwaysSet）。按故障计，一次运行只发生一次，状态数不翻倍。
        # 打开时 X 正弹着允许窗口，等于点了允许（X 进等提示条）；其余只改以后的请求
        on = "X" not in host[6]
        def f(h, on=on):
            h.env = h.env | {"toggle"}
            if not on:
                h.always = h.always - {"X"}
                return
            h.always = h.always | {"X"}
            if h.mode == "asking" and h.queue[0] == "X":
                h.queue = h.queue[1:]
                h.mode, h.cur, h.how = "banner", "X", "always"
                h.show("X")
                if MUTATE or h.exc:
                    h.to_session()
        emit(f"主人在分享管理里{'打开' if on else '关掉'} X 的总是允许", f)
    if host[4] and fault_ok(env, "off"):
        def f(h):
            h.env = h.env | {"off"}
            h.allow = False
            for q in h.queue:
                h.clients = send(h.clients, q, ("refused", "NOT_OPEN"))
            h.queue = ()
            if h.mode in ("banner", "session", "grace"):
                h.end("NOT_OPEN")
            elif h.mode == "asking":
                h.mode = "idle"
        emit("关掉「允许被控」", f)
    if not host[4] and "on" not in env:
        def f(h):
            h.env = h.env | {"on"}
            h.allow = True
        emit("重新打开「允许被控」", f)
    # 锁屏 / 注销到登录界面（组网服务从系统 API 得知，和判定在同一步）；之后解锁 / 登录回到普通桌面
    if fault_ok(env, "lock"):
        def f(h):
            h.env = h.env | {"lock"}
            h.exc = True
            h.restore = False
            if h.mode == "banner":
                h.to_session()  # 等提示条时判定为例外
        emit("被控电脑锁屏（后台模式还在）", f)
    if fault_ok(env, "logout"):
        def f(h):
            h.env = h.env | {"logout"}
            h.exc = True
            h.restore = False
            h.alive, h.banner = False, None  # 注销：后台模式随用户会话退出；例外里不算提示条失败
            if h.mode == "banner":
                h.to_session()
        emit("被控电脑注销到登录界面（后台模式退出）", f)
    if host[13] and "unlock" not in env:
        def f(h):
            h.env = h.env | {"unlock"}
            h.exc = False
            if "logout" in h.env:
                h.alive = True  # 登录后后台模式随之起来
            if FIX_RESTORE and h.mode in ("session", "grace"):
                h.show(h.cur)
                h.restore = True
        emit("回到普通桌面（解锁 / 登录）", f)
    if fault_ok(env, "crash"):
        def f(h):
            h.env = h.env | {"crash"}
            # 组网服务重启：内存里的准入状态全丢；请求流断开，等待中的控制端收到 UNAVAILABLE
            for (p, st, _, _) in h.clients:
                if st in ("wait", "allowed"):
                    h.clients = send(h.clients, p, ("refused", "UNAVAILABLE"))
            h.mode, h.cur, h.queue, h.grant, h.how = "idle", None, (), "none", None
            h.reports, h.streamended = (), frozenset()
            h.agent_q = (("hide",),)  # 后台模式和组网服务的连接断了，收起提示条
            if FIX_CRASH_KICK:
                cut_streams(h, list(h.real))
                h.kick_q = ()
        emit("组网服务崩溃后重启", f)
    return out


def explore():
    """广度优先穷举。为了省内存，已见状态只存 64 位指纹（Python 的 hash；几百万个状态时撞车概率在百万分之一量级），
    父指针和边都存成整数数组；只有还没展开的状态保留完整内容。"""
    init = initial()
    ids = {hash(init): 0}
    par, pdesc = array("q", [-1]), array("i", [-1])
    dlist, dix = [], {}
    done = bytearray([1 if is_done(init) else 0])
    esrc, edst = array("i"), array("i")
    dq = deque([(0, init)])
    n = 0
    while dq:
        i, s = dq.popleft()
        n += 1
        for desc, t, viol in events(s):
            d = dix.get(desc)
            if d is None:
                d = dix[desc] = len(dlist)
                dlist.append(desc)
            if viol:
                return n, None, (path_of(par, pdesc, dlist, i) + [desc], viol)
            k = hash(t)
            j = ids.get(k)
            if j is None:
                j = ids[k] = len(par)
                par.append(i)
                pdesc.append(d)
                done.append(1 if is_done(t) else 0)
                dq.append((j, t))
            esrc.append(i)
            edst.append(j)
        if n % 200000 == 0:
            print(f"  …已查 {n} 个状态", flush=True)
    return n, (par, pdesc, dlist, done, esrc, edst), None


def path_of(par, pdesc, dlist, j):
    steps = []
    while par[j] >= 0:
        steps.append(dlist[pdesc[j]])
        j = par[j]
    return list(reversed(steps))


def is_done(s):
    host, agent, sun, clients, env = s
    h = H(s)
    return host[0] == "idle" and not sun[0] and quiescent(h) and all(c[1] in ("idle", "done") for c in clients)


def main():
    print(f"故障种类：{ONLY_FAULT or '全部'}，最多 {FAULTS} 次；每人请求 {TRIES} 次；消息通道最多积 {MAXQ} 条")
    print(f"修复：F1 等踢掉确认={FIX_KICK_ACK}  F2 崩溃踢光={FIX_CRASH_KICK}  F4 回报带编号={FIX_REPORT_SEQ}  "
          f"F5 例外结束补出={FIX_RESTORE}  故意改坏={MUTATE}")
    n, g, bad = explore()
    if bad:
        steps, viol = bad
        print("违反规则：", "；".join(viol))
        print("最短路径：")
        for i, d in enumerate(steps, 1):
            print(f"  {i}. {d}")
        return 1
    par, pdesc, dlist, done, esrc, edst = g
    # 活性：每个可达状态都能走到“全部安静”的状态（没有卡死、没有永远等着的控制端）。
    # 反向图用计数排序建成压缩邻接表，再从安静状态反向广度优先。
    N = len(par)
    start = array("i", [0]) * (N + 1)
    for t in edst:
        start[t + 1] += 1
    for x in range(N):
        start[x + 1] += start[x]
    fill = array("i", start)
    rev = array("i", [0]) * len(edst)
    for s_, t in zip(esrc, edst):
        rev[fill[t]] = s_
        fill[t] += 1
    del fill
    can = bytearray(done)
    dq = deque(x for x in range(N) if done[x])
    while dq:
        t = dq.popleft()
        for k in range(start[t], start[t + 1]):
            s_ = rev[k]
            if not can[s_]:
                can[s_] = 1
                dq.append(s_)
    print(f"可达状态 {N} 个，规则全部守住")
    stuck = [x for x in range(N) if not can[x]]
    if stuck:
        x = min(stuck)  # 编号按广度优先分配，最小的就是路径最短的
        print(f"活性：{len(stuck)} 个状态走不到安静状态（卡死）。最短路径：")
        for i, d in enumerate(path_of(par, pdesc, dlist, x), 1):
            print(f"  {i}. {d}")
        return 1
    print("活性：每个状态都能回到空闲、没有控制端永远等着")
    return 0


if __name__ == "__main__":
    sys.exit(main())
