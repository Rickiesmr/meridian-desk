"""K-05 冒烟：真的后台模式（Moonlight.exe --agent）+ 假组网两台电脑。
1. 控制端 Connect → 被控端后台模式画出提示条、带 show_seq 回报 → 拿到放行码；
2. 被控端锁屏、解锁 → 组网服务重发提示条（show_seq+1），后台模式 1 秒内回报 → 会话不结束；
3. 再锁屏，杀掉后台模式，解锁 → 没人补出 → 1 秒后会话以 BANNER_FAILED 结束。
"""
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
import uuid
from pathlib import Path

ROOT = Path(r"F:\01_Project\Pr_RemoteControl")
sys.path.insert(0, str(ROOT / "tests" / "acceptance"))
from fakenet import FakeNet  # noqa: E402
from live import BIN, EXE, HOST, IPC, Proxy, build  # noqa: E402

build()
net, proxy = FakeNet(), Proxy()
procs = []


def start(name, os_name):
    node = net.add(name, "alice", os_name, logged_in=True)
    d = Path(tempfile.mkdtemp(prefix="meridiandesk-k05-"))
    (d / "settings.json").write_text(json.dumps({"schema_version": 1, "allow_control": True}))
    env = dict(os.environ, MERIDIANDESK_DATA_DIR=str(d), MERIDIANDESK_FAKENET=net.base, MERIDIANDESK_FAKENET_TOKEN=node.token,
               MERIDIANDESK_INSTALL_ID=str(uuid.uuid4()), MERIDIANDESK_FAKE_OS=os_name)
    p = subprocess.Popen([str(BIN / ("meridiandesk-svc" + EXE))], env=env,
                         stdout=open(d / "stdout.txt", "w", encoding="utf-8"), stderr=subprocess.STDOUT)
    procs.append(p)
    while not (d / "hostctl.addr").exists():
        time.sleep(0.05)
    time.sleep(0.2)
    return node, (d / "ipc.addr").read_text().strip(), (d / "hostctl.addr").read_text().strip(), d


ctl_node, ctl_ipc, _, _ = start("书房电脑", "mac")
host_node, host_ipc, host_hostctl, host_dir = start("客厅电脑", "win")


def on_cmd(m):
    fp = m.get("kick_client_cert_sha256")
    if fp:
        print("推流进程：收到踢人", fp[:8])
        proxy.watch(host_hostctl, HOST + "Kicked", {"client_cert_sha256": fp}, lambda _: None)


proxy.watch(host_hostctl, HOST + "Commands", {}, on_cmd)

agent_log = open(host_dir / "agent.txt", "w", encoding="utf-8")
exe = ROOT / "build" / "mlq" / "app" / "release" / "Moonlight.exe"
env = dict(os.environ, MERIDIANDESK_IPC=host_ipc, PATH=r"C:\Qt\6.11.3\msvc2022_64\bin;" + os.environ["PATH"])
agent = subprocess.Popen([str(exe), "--agent"], env=env, stdout=agent_log, stderr=subprocess.STDOUT)
procs.append(agent)
time.sleep(4)

# 控制端设备列表里找到被控端
devs = {}
proxy.watch(ctl_ipc, IPC + "WatchDevices", {}, lambda m: devs.update(m))
deadline = time.monotonic() + 15
dev = None
while dev is None and time.monotonic() < deadline:
    dev = next((d["id"] for d in devs.get("devices", []) if d["name"] == "客厅电脑" and d.get("can_connect")), None)
    time.sleep(0.2)
assert dev, f"控制端列表里没有可连的客厅电脑：{devs}"

events = []
proxy.watch(ctl_ipc, IPC + "Connect", {"device_id": dev, "stream_client_cert_sha256": "ab" * 32},
            lambda m: (events.append(m), print("控制端收到：", json.dumps(m, ensure_ascii=False)[:140])))
t0 = time.monotonic()
while not any(m.get("grant") for m in events) and time.monotonic() - t0 < 10:
    time.sleep(0.05)
print(f"1. 放行用了 {time.monotonic() - t0:.2f} 秒" if any(m.get("grant") for m in events) else "1. 没放行！")


def set_locked(v):
    net.update(lambda: setattr(host_node, "locked", v))
    net.wait_acked([host_node.token])


set_locked(True)
time.sleep(0.5)
set_locked(False)
time.sleep(2.5)
ended = [m for m in events if m.get("ended")]
print("2. 解锁后会话", "结束了：" + json.dumps(ended, ensure_ascii=False) if ended else "继续（后台模式补出了）")

set_locked(True)
agent.kill()
agent.wait(5)
time.sleep(0.5)
set_locked(False)
time.sleep(0.3)
print("   解锁后 0.3 秒（假时钟未推进）会话结束了吗：", any(m.get("ended") for m in events))
t1 = time.monotonic()
net.advance(1.0)  # 假时钟推进到补出时限
while not any(m.get("ended") for m in events) and time.monotonic() - t1 < 5:
    time.sleep(0.05)
ended = [m for m in events if m.get("ended")]
print(f"3. 后台模式没了再解锁、假时钟推进 1 秒：{time.monotonic() - t1:.2f} 秒内", json.dumps(ended, ensure_ascii=False) if ended else "会话没结束！")

for p in procs:
    if p.poll() is None:
        p.kill()
print("后台模式日志：")
agent_log.close()
print("\n".join(l for l in (host_dir / "agent.txt").read_text(encoding="utf-8", errors="replace").splitlines() if "meridiandesk" in l))
