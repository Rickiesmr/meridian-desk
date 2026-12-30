"""本机试主界面用：起假组网和两台“电脑”（组网服务测试构建），打印各自的本机接口地址，一直跑到输入 quit 或 Ctrl+C。

主界面没有 Mac 也能在一台 Windows 上看设备页、点连接、看对方提示条、走首次向导、看本机设置的权限清单：
  python tools/dev/fake_pair.py [--fresh] [--mac-perms none|all]
  set MERIDIANDESK_IPC=<控制端地址> && build\\mlq\\app\\release\\Moonlight.exe            （设备页 / 首次向导）
  set MERIDIANDESK_IPC=<被控端地址> && build\\mlq\\app\\release\\Moonlight.exe --agent    （后台模式提示条）
  set MERIDIANDESK_IPC=<被控端地址> && build\\mlq\\app\\release\\Moonlight.exe            （Mac 那台的本机设置：权限清单）
--fresh：控制端“刚装好”——没登录组网、没开允许被控，主界面会先走首次向导；向导里点登录后 3 秒假浏览器自动完成授权。
--mac-perms：Mac 推流进程回报的权限，默认 all（K-01 的连接流程要它）；none 时 Mac 显示“缺少权限”，
  运行中输入 `grant 屏幕录制` / `grant 辅助功能` 模拟用户在系统设置里授权（R-003 不用重启软件）。
--fleet：设备列表的全部样子（K-02）——再加客厅电脑（直连被挡，走中继）、旧电脑（版本过旧）、bob 分享来的爸爸的电脑、
  开了 FileVault 后离线的办公室 iMac，以及不该显示的 iPhone 和 NAS。运行中输入 `block 客厅电脑` / `unblock 客厅电脑`
  挡住或放开直连，再在检查器里点“重新检测”。
--fallback：兜底远程桌面（K-08，R-010）——再加开了兜底的家里台式机（Win 专业版）、妈妈的笔记本（Win 家庭版）
  和工作室 iMac（Mac，配一个本机 5901 上的假屏幕共享 tools/dev/fake_vnc.py），MacBook Pro 没开兜底。
  在检查器里点“用兜底远程桌面连接”：台式机会真的打开系统的远程桌面连接（连假地址，连不上，关掉即可），
  工作室 iMac 打开内置 VNC 查看器（主界面要再设 MERIDIANDESK_VNC_ADDR=127.0.0.1:5901，K-08b），另外两台说明为什么不能连。控制端自己的本机设置里能拨「兜底远程桌面」看开启前的确认。
运行中输入 `crash`：MacBook Pro 的推流进程连着 3 次拉起后马上退出，列表上它变成“推流服务异常”，
  在检查器里点“远程重启服务”恢复（K-07，R-009）。组网服务守护的是测试构建的占位进程（fakehost），不是真推流。
断网重连（K-09，R-018）：连上后输入 `drop 书房电脑`（或 MacBook Pro）断网，主界面盖上“正在重连”；`restore 书房电脑`
  恢复，工具条下方提示“已恢复画面”。`advance 61` 把假时钟拨过 60 秒，看“会话已断开”（假组网的时钟不自己走）。
iPhone 配对（K-11，R-019）：输入 `iphone add` 模拟 alice 的 iPhone 在 Moonlight 里添加 MacBook Pro，打印它显示的 PIN；
  在 MacBook Pro 的主界面（MERIDIANDESK_IPC=被控端地址）本机设置「iPhone 配对」里输入。`iphone connect` 模拟它开流：
  被控端提示条写“alice（iPhone）正在控制这台电脑”。`iphone add bob` 模拟 bob 的 iPhone（组网服务拒绝，设置页不提示）。
  被控端的后台模式（`--agent`，同一个 MERIDIANDESK_IPC）在屏幕右上角弹“「iPhone」在请求配对”（K-10）。
掉线和过期提醒（K-10，R-013）：`drop 书房电脑` 再 `advance 601`，alice 其他电脑的后台模式弹“书房电脑 离线了”；
  `expire MacBook Pro 14` 让 MacBook Pro 的组网登录 14 天后过期，它的后台模式弹“本机的组网登录 14 天后过期”和“去后台关闭过期”。
--share：分享与允许（K-06，R-006）——MacBook Pro 分享给了 bob 和 carol（已接受），再起 bob 的电脑、carol 的笔记本，
  MacBook Pro 预先有 4 条连接记录。MacBook Pro 的主界面侧栏点“分享管理”看名单、“总是允许”开关和“最近谁连过”。
  输入 `ask bob`：bob 的电脑向 MacBook Pro 请求控制，MacBook Pro 的后台模式（--agent）顶上弹允许弹窗；
  再 `ask carol` 排在后面，弹窗底下写“还有 1 个请求在排队：carol”。允许之后被控端提示条写“bob（bob 的电脑）正在控制这台电脑”
  （没有真推流，放行后的握手会失败，控制端那边会断开，这里只看被控端）。
关于和自动更新（K-12，R-014、R-015）：本机设置最下面是“关于”。`release 0.2.0` 在假发布页上发新版本并把时钟拨过一天：
  后台模式弹“一体远控 0.2.0 可以更新”和“去更新”（点了拉起主窗口、停在本机设置），本机设置顶上多一张“可以更新”卡片。
  卡片上点“更新”会让那台的组网服务按假安装程序退出（验收测试里驱动会重新起它，这里不会），本脚本随之结束。
显示缩放（R-044）：两台都报了能选的档——书房电脑是 Windows 的 100%～300%，MacBook Pro 每块屏幕 4 档“看起来像”多大。
  连上以后在串流工具条的显示器面板里点一档，约 0.3 秒后改好，这里打印一行；会话结束改回原来那档。
  `refuse scale` 之后点哪一档都改不成（对方的系统没有接受），`accept scale` 恢复。

假组网里没有真的推流进程：放行之后的握手会失败（“连不上那台电脑的推流服务”），出画面要真机（K-01 evidence.md）；
本脚本替推流进程订阅 hostctl 指令、收到踢人就回报 Kicked（同验收驱动），被控端的提示条才会按 F1 收起。
只给开发用，不进安装包；组网服务用 build tag fakenet 编，和验收测试同一份（tests/acceptance/live.py）。
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import secrets
import signal
import subprocess
import sys
import tempfile
import threading
import time
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
# 假屏幕共享的测试账号（只在本机 127.0.0.1 上，不是谁的真密码）
VNC_USER, VNC_PASSWORD = "dev", "dev-pass"
sys.path.insert(0, str(ROOT / "tests" / "acceptance"))
from fakenet import FakeNet  # noqa: E402
from live import BIN, EXE, HOST, IPC, Proxy, ReleasePage, build, poll, read_addr  # noqa: E402

PERMS = {"屏幕录制": "screen_recording", "辅助功能": "accessibility"}
# --fleet 时大家说 2.0、旧电脑说 1.0：大版本 2 第一个支持它的一体远控版本假装是 0.2
FLEET_TABLE = "1=0.1;2=0.2"


def start(net: FakeNet, name: str, os_name: str, ready: bool, owner: str = "alice", protocol: str = "",
          filevault: bool = False, edition: str = "pro", fallback: bool = False, form: str = "",
          files: dict[str, str] | None = None) -> tuple[subprocess.Popen, Path]:
    """起一台“电脑”，默认组网账号 alice。ready：已登录、允许被控已打开；否则是刚装好的。返回进程和数据目录。
    protocol 不为空时假装说这个设备间协议版本（--fleet 的“版本过旧”，版本表 FLEET_TABLE）。
    edition：Windows 的 pro / home；fallback：兜底远程桌面开着（--fallback）。form：电脑形态 desktop / laptop / mini / imac，
    空时 Win 按台式机、Mac 按笔记本。每 5 秒测一次延迟（列表“直连 12 毫秒”、检查器曲线）。
    files：起服务前先写进数据目录的文件（--share 的连接记录 history.jsonl）。"""
    node = net.add(name, owner, os_name, logged_in=ready)
    node.filevault, node.edition = filevault, edition
    d = Path(tempfile.mkdtemp(prefix="meridiandesk-dev-"))
    (d / "settings.json").write_text(json.dumps({"schema_version": 1, "allow_control": ready, "fallback_desktop": fallback}))
    for fname, text in (files or {}).items():
        (d / fname).write_text(text, encoding="utf-8", newline="\n")
    env = dict(os.environ, MERIDIANDESK_DATA_DIR=str(d), MERIDIANDESK_FAKENET=net.base, MERIDIANDESK_FAKENET_TOKEN=node.token,
               MERIDIANDESK_INSTALL_ID=str(uuid.uuid4()), MERIDIANDESK_FAKE_OS=os_name, MERIDIANDESK_FAKE_FORM=form, MERIDIANDESK_LATENCY_EVERY="5s",
               MERIDIANDESK_UPDATE_URL=ReleasePage.of(net).manifest_url, MERIDIANDESK_UPDATE_KEY=ReleasePage.of(net).pub)
    if protocol:
        env.update(MERIDIANDESK_FAKE_PROTOCOL=protocol, MERIDIANDESK_FAKE_VERSION_TABLE=FLEET_TABLE)
    p = subprocess.Popen([str(BIN / ("meridiandesk-svc" + EXE))], env=env,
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
    return read_addr(f)


def fleet(net: FakeNet) -> list[subprocess.Popen]:
    """--fleet 的其余电脑（K-02 设备列表的各种样子）。办公室 iMac 先上线让控制端握手、记下 FileVault，再离线。"""
    procs = []
    for name, os_name, owner, proto, form in (("客厅电脑", "win", "alice", "2.0", ""), ("旧电脑", "win", "alice", "1.0", "laptop"),
                                              ("爸爸的电脑", "win", "bob", "2.0", ""), ("办公室 iMac", "mac", "alice", "2.0", "imac")):
        p, d = start(net, name, os_name, True, owner=owner, protocol=proto, filevault=name == "办公室 iMac", form=form)
        addr(d, p)
        procs.append(p)
    nodes = {n.name: n for n in net.nodes.values()}
    def setup():
        nodes["爸爸的电脑"].shared_to.add("alice")
        nodes["客厅电脑"].direct_blocked = True
        for k in [k for k in net.links if nodes["客厅电脑"].id in k]:
            del net.links[k]  # 控制端看到它时还没挡：忘掉那次看到的直连
    net.update(setup)
    net.add("iPhone", "alice", "ios", online=True)
    net.add("NAS", "alice", "linux", online=True)
    time.sleep(3)  # 等控制端和 iMac 握完手
    imac = procs.pop()
    imac.kill()
    net.update(lambda: (setattr(nodes["办公室 iMac"], "online", False), nodes["办公室 iMac"].listen.clear()))
    return procs


def sample_history(now: float) -> str:
    """--share 的 MacBook Pro 预先有的 4 条连接记录（history.jsonl 的格式，src/svc/history），旧的在前。"""
    def at(ago_hours: float) -> str:
        return time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime(now - ago_hours * 3600))
    rows = [(150, "bob", "bob 的电脑", 8 * 60, "asked"), (26, "alice", "书房电脑", 65 * 60, "own"),
            (5, "carol", "carol 的笔记本", 40, "asked"), (2, "bob", "bob 的电脑", 23 * 60, "always")]
    return "".join(json.dumps({"v": 1, "at": at(h), "person_id": who, "who": who, "from_device": dev, "seconds": sec, "how": how},
                              ensure_ascii=False) + "\n" for h, who, dev, sec, how in rows)


def ask(proxy: Proxy, ipc: str, target: str):
    """以某台电脑的主界面身份点“连接”target（ipc.Connect 流）：打印控制端看到的等待、拒绝、放行。"""
    found: dict[str, str] = {}
    seen = threading.Event()

    def on_list(m):
        for d in m.get("devices", []):
            if d.get("name") == target and not d.get("is_self"):
                found["id"] = d["id"]
                seen.set()
    proxy.watch(ipc, IPC + "WatchDevices", {}, on_list)  # 设备列表只有订阅；订着不退，每次 ask 多一条，开发用无所谓
    seen.wait(5)
    dev = found.get("id")
    if dev is None:
        print(f"列表里没有 {target}", flush=True)
        return
    def on_msg(m):
        for k in ("waiting_seconds_left", "refused", "grant", "ended"):
            if k in m:
                print(f"控制端看到：{k} {json.dumps(m[k], ensure_ascii=False) if k != 'grant' else ''}", flush=True)
                break
    proxy.watch(ipc, IPC + "Connect", {"device_id": dev, "stream_client_cert_sha256": secrets.token_hex(32)}, on_msg)


def crash_host(net: FakeNet, d: Path):
    """让这台电脑的推流进程连着 3 次拉起后 1 秒就退出：守护标“推流服务异常”、停止自动重启（R-009）。"""
    pid_file = d / "host.pid"

    def pid() -> int:
        try:
            return int(read_addr(pid_file))
        except FileNotFoundError:
            return 0
    for _ in range(3):
        for _ in range(10):  # 守护 10 秒内会再拉起
            if pid():
                break
            net.advance(1)
            time.sleep(0.2)
        net.advance(1)
        old = pid()
        if not old:
            return
        os.kill(old, signal.SIGTERM)
        poll(lambda: pid() != old, 5)


# 推流进程正在做的 iPhone PIN 配对：配对编号 →（iPhone 上显示的 PIN，手机证书指纹）。和验收驱动一样（tests/acceptance/live.py）
PAIRINGS: dict[str, tuple[str, str]] = {}
PHONE_FP = hashlib.sha256(b"fake iphone").hexdigest()


SCALE_SECONDS = 0.3  # 假装系统改一次缩放花的时间：够看清面板上“正在改”的样子
REFUSE_SCALE = threading.Event()  # refuse scale：假装系统不接受改缩放


def scale_steps(os_name: str) -> tuple[list[dict], dict]:
    """一块屏幕能选的缩放和推荐的那一档（hostctl.proto DisplayScale）：Windows 是百分比，Mac 是“看起来像”多大。"""
    if os_name == "win":
        return [{"percent": p} for p in (100, 125, 150, 175, 200, 225, 250, 300)], {"percent": 150}
    steps = [{"looks_like_width": w, "looks_like_height": w * 9 // 16} for w in (1024, 1280, 1600, 1920)]
    return steps, steps[1]


def act_as_stream_process(proxy: Proxy, hostctl: str, name: str, os_name: str, displays: int = 1):
    """扮演推流进程那一端：回报能采集的显示器，照做踢人并回报，切显示器时打印一行，改显示缩放并回报，主人输了 PIN 就核对并回报
    配对结果（hostctl 契约，src/protocol/hostctl.proto）。多块显示器时主显示器是第 2 块（和验收驱动一样，默认推的是主显示器，不是第一块）。"""
    primary = 1 if displays == 1 else 2
    screens = {i: {"index": i, "primary": i == primary, "width": 2560 if i == primary else 1920, "height": 1440 if i == primary else 1080}
               for i in range(1, displays + 1)}
    for d in screens.values():
        d["scale_steps"], d["recommended_scale"] = scale_steps(os_name)
        d["scale"] = d["recommended_scale"]

    def report():
        proxy.watch(hostctl, HOST + "ReportDisplays", {"displays": list(screens.values())}, lambda _: None)

    def finish_scale(c):
        d, code = screens[c["display_index"]], "SCALE_FAILED" if REFUSE_SCALE.is_set() else ""
        if not code:
            d["scale"] = c["scale"]
        proxy.watch(hostctl, HOST + "DisplayScaleFinished", {"request_id": c["request_id"], "code": code, "display": d}, lambda _: None)
        print(json.dumps({"stream_process": name, "display": d["index"], "scale": d["scale"], "code": code}, ensure_ascii=False), flush=True)

    def on_command(m):
        if m.get("set_display_scale"):
            # 换个线程等：这里是 testproxy 的读线程，在这里睡会把别的消息也压住
            threading.Timer(SCALE_SECONDS, finish_scale, (m["set_display_scale"],)).start()
            return
        sp = m.get("submit_pin")
        if sp:
            pin, fp = PAIRINGS.pop(sp.get("pairing_id", ""), ("", ""))
            ok = bool(pin) and sp.get("pin") == pin
            proxy.watch(hostctl, HOST + "PairingFinished", {"pairing_id": sp.get("pairing_id", ""), "ok": ok,
                                                           "client_cert_sha256": fp if ok else "", "code": "" if ok else "PIN_WRONG"},
                        lambda _: None)
            print(f"iPhone 配对{'成功' if ok else '失败：PIN 不对'}", flush=True)
            return
        fp = m.get("kick_client_cert_sha256")
        if fp:
            proxy.watch(hostctl, HOST + "Kicked", {"client_cert_sha256": fp}, lambda _: None)
            for d in screens.values():  # 会话结束：改过的缩放改回原来那档
                d["scale"] = d["recommended_scale"]
            report()
        if m.get("switch_display_index"):
            print(json.dumps({"stream_process": name, "switch_display": m["switch_display_index"]}, ensure_ascii=False), flush=True)
    proxy.watch(hostctl, HOST + "Commands", {}, on_command)
    report()


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--fresh", action="store_true", help="控制端刚装好：没登录、没开允许被控（走首次向导）")
    ap.add_argument("--mac-perms", choices=("none", "all"), default="all", help="Mac 推流进程回报的权限")
    ap.add_argument("--crash", action="store_true", help="起好后马上执行一次 crash（在后台跑、没法输入时用）")
    ap.add_argument("--fleet", action="store_true", help="设备列表的全部样子：中继、版本过旧、分享来的、离线（K-02）")
    ap.add_argument("--fallback", action="store_true", help="兜底远程桌面：开了兜底的 Win 专业版、Win 家庭版（K-08）")
    ap.add_argument("--share", action="store_true", help="分享与允许：MacBook Pro 分享给 bob、carol，ask 人名 发请求（K-06）")
    args = ap.parse_args()
    build()
    net = FakeNet()
    net.auto_login = 3.0
    net.jitter = True
    proxy = Proxy()
    procs = []
    perms = {k: args.mac_perms == "all" for k in PERMS}
    mac_hostctl, mac_dir = "", None
    guests: dict[str, str] = {}  # --share：被分享人 → 他那台的本机接口地址

    def report():
        proxy.call(mac_hostctl, HOST + "ReportPermissions", {PERMS[k]: v for k, v in perms.items()})

    proto = "2.0" if args.fleet else ""
    try:
        for name, os_name, role, ready in (("书房电脑", "win", "控制端", not args.fresh), ("MacBook Pro", "mac", "被控端", True)):
            files = {"history.jsonl": sample_history(time.time())} if args.share and os_name == "mac" else None
            p, d = start(net, name, os_name, ready, protocol=proto, files=files)
            procs.append(p)
            print(f"{role}「{name}」MERIDIANDESK_IPC={addr(d, p)}  日志 {d / 'stdout.txt'}", flush=True)
            hostctl = read_addr(d / "hostctl.addr")
            act_as_stream_process(proxy, hostctl, name, os_name, displays=2 if os_name == "mac" else 1)
            if os_name == "mac":
                mac_hostctl, mac_dir = hostctl, d
                report()
        if args.fleet:
            procs += fleet(net)
        if args.fallback:
            for name, os_name, edition, form in (("家里台式机", "win", "pro", ""), ("妈妈的笔记本", "win", "home", "laptop"),
                                                 ("工作室 iMac", "mac", "pro", "imac")):
                p, d = start(net, name, os_name, True, edition=edition, fallback=True, form=form)
                addr(d, p)
                procs.append(p)
            # 工作室 iMac 的“屏幕共享”：假的，在本机 5901 上（假组网的 100.64 地址本机连不到，主界面靠 MERIDIANDESK_VNC_ADDR 改连这里）
            procs.append(subprocess.Popen([sys.executable, "-X", "utf8", str(ROOT / "tools/dev/fake_vnc.py"), "--port", "5901",
                                           "--user", VNC_USER, "--password", VNC_PASSWORD, "--name", "工作室 iMac"],
                                          # 显式交出标准输出：Windows 上不指定时子进程拿不到父进程的管道，第一次打印就崩（vnc_smoke.py 读它的事件）。
                                          # 标准输入给空设备：本脚本一直同步读着自己的标准输入（管道时），子进程共用同一个管道会在启动时卡住
                                          stdin=subprocess.DEVNULL, stdout=sys.stdout, stderr=sys.stderr))
            print(f"工作室 iMac 的假屏幕共享：MERIDIANDESK_VNC_ADDR=127.0.0.1:5901，账号 {VNC_USER}，密码 {VNC_PASSWORD}", flush=True)
        if args.share:
            mbp = next(n for n in net.nodes.values() if n.name == "MacBook Pro")
            for who, name, form in (("bob", "bob 的电脑", ""), ("carol", "carol 的笔记本", "laptop")):
                p, d = start(net, name, "win", True, owner=who, form=form)
                guests[who] = addr(d, p)
                print(f"被分享人「{name}」MERIDIANDESK_IPC={guests[who]}", flush=True)
                procs.append(p)
            net.update(lambda: mbp.shared_to.update({"bob", "carol"}))
            print("MacBook Pro 已分享给 bob、carol。输入 ask bob / ask carol 发控制请求", flush=True)
        if args.crash:
            crash_host(net, mac_dir)
        print("跑着呢。输入 grant 屏幕录制 / grant 辅助功能 模拟授权，block / unblock 客厅电脑，crash，"
              "drop / restore 电脑名、advance 秒数（断网重连），stop 停控制端自己的服务，quit 结束", flush=True)
        for line in sys.stdin:
            cmd = line.split()
            if cmd[:1] == ["quit"]:
                return 0
            if cmd == ["stop"]:  # 控制端本机的组网服务没了：看主界面怎么显示（ui_shots.py 的 down）
                procs[0].kill()
                procs[0].wait()
                print("控制端的组网服务已停", flush=True)
                continue
            if len(cmd) == 2 and cmd[0] == "grant" and cmd[1] in perms:
                perms[cmd[1]] = True
                report()
                print(f"已授权：{cmd[1]}", flush=True)
            elif len(cmd) == 2 and cmd[0] in ("block", "unblock"):
                node = next((n for n in net.nodes.values() if n.name == cmd[1]), None)
                if node:
                    net.update(lambda: setattr(node, "direct_blocked", cmd[0] == "block"))
                    print(f"{cmd[1]} 直连{'被挡' if cmd[0] == 'block' else '放开'}，去检查器点“重新检测”", flush=True)
            elif len(cmd) >= 2 and cmd[0] in ("drop", "restore"):
                name = " ".join(cmd[1:])
                node = next((n for n in net.nodes.values() if n.name == name), None)
                if node is None:
                    print(f"没有叫 {name} 的电脑", flush=True)
                elif cmd[0] == "drop":
                    net.cut(node)
                    print(f"{name} 断网了：连接全断，别人连不上它", flush=True)
                else:
                    net.update(lambda: (setattr(node, "online", True), setattr(node, "down", False)))
                    print(f"{name} 恢复上网", flush=True)
            elif len(cmd) >= 3 and cmd[0] == "expire" and cmd[-1].isdigit():
                name = " ".join(cmd[1:-1])
                node = next((n for n in net.nodes.values() if n.name == name), None)
                if node is None:
                    print(f"没有叫 {name} 的电脑", flush=True)
                else:
                    net.update(lambda: setattr(node, "key_expiry", net.now + int(cmd[-1]) * 86400))
                    print(f"{name} 的组网登录 {cmd[-1]} 天后过期", flush=True)
            elif len(cmd) == 2 and cmd[0] == "advance" and cmd[1].isdigit():
                net.advance(int(cmd[1]))
                print(f"假时钟往前拨了 {cmd[1]} 秒", flush=True)
            elif cmd in (["refuse", "scale"], ["accept", "scale"]):
                (REFUSE_SCALE.set if cmd[0] == "refuse" else REFUSE_SCALE.clear)()
                print("改显示缩放：" + ("假装系统不接受" if cmd[0] == "refuse" else "照常"), flush=True)
            elif cmd[:1] == ["iphone"] and len(cmd) >= 2 and cmd[1] in ("add", "connect"):
                owner = cmd[2] if len(cmd) > 2 else "alice"
                phone_name = "iPhone" if owner == "alice" else f"{owner} 的 iPhone"
                phone = next((n for n in net.nodes.values() if n.name == phone_name), None) or net.add(phone_name, owner, "ios", online=True)
                fp = PHONE_FP if owner == "alice" else hashlib.sha256(owner.encode()).hexdigest()
                if cmd[1] == "add":
                    pin, pid = f"{secrets.randbelow(10000):04d}", secrets.token_hex(8)
                    r = proxy.call(mac_hostctl, HOST + "PinRequested", {"pairing_id": pid, "client_name": phone_name,
                                                                        "client_address": phone.addr})
                    if r.get("code"):
                        print(f"{phone_name} 请求配对被拒（{r['code']}）：不是本机主人的 iPhone", flush=True)
                    else:
                        PAIRINGS[pid] = (pin, fp)
                        print(f"{phone_name} 上 Moonlight 显示 PIN：{pin}，去 MacBook Pro 的本机设置「iPhone 配对」里输入", flush=True)
                else:
                    code = ""
                    for launch in (False, True):
                        r = proxy.call(mac_hostctl, HOST + "AuthorizeStream", {"client_cert_sha256": fp, "client_address": phone.addr,
                                                                              "grant_token": "", "is_launch": launch})
                        if not r.get("allowed"):
                            code = r.get("code") or "GRANT_INVALID"
                            break
                    print(f"{phone_name} {'连上了，看 MacBook Pro 的提示条' if not code else '连不上：' + code}", flush=True)
            elif len(cmd) == 2 and cmd[0] == "ask" and cmd[1] in guests:
                ask(proxy, guests[cmd[1]], "MacBook Pro")
            elif len(cmd) == 2 and cmd[0] == "release":
                ReleasePage.of(net).publish(cmd[1])
                net.advance(24 * 3600)  # 到下一次每日检查更新（timing.UpdateCheckEvery）
                print(f"发布页上有了 {cmd[1]}，假时钟拨过一天：各台的后台模式弹“可以更新”通知，本机设置顶上有“可以更新”卡片、侧栏角标加 1", flush=True)
            elif cmd == ["crash"]:
                crash_host(net, mac_dir)
                print("MacBook Pro 的推流进程连着失败 3 次，去检查器点“远程重启服务”", flush=True)
            elif cmd:
                print("不认识：只有 grant 屏幕录制、grant 辅助功能、block / unblock 电脑名、crash、drop / restore 电脑名、"
                      "advance 秒数、expire 电脑名 天数、refuse / accept scale、iphone add / connect [bob]、release 版本号、ask bob / carol（--share）、quit", flush=True)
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
