"""T-R047-3：文件传输窗口从头到尾真传一遍（specs/001-一体化远控/spec.md R-047）。

控制端是真的 FileTransfer（files_e2e.cpp，和主界面同一份目标文件），中间是两台真实组网服务（假组网），被控端是真的后台模式
（Moonlight.exe --agent）。传大文件、几百个小文件、空文件夹，传完两边逐个比散列；中途暂停、取消、改源文件、断网再恢复、断开会话。
后台模式跑在看不见的桌面上，屏幕上不出现任何东西；只在临时目录里读写。先编过主界面（tools/build/moonlight.cmd）。
用法：python tools/dev/files_e2e.py。退出码 0 = 全过。
"""
from __future__ import annotations

import hashlib
import json
import os
import random
import subprocess
import sys
import tempfile
import time
import uuid
from pathlib import Path

from app_objects import ROOT, compile_test, environment
from tray_quit_smoke import BIN, EXE, HOST, IPC, FakeNet, Proxy, build, k, launch, u, until

AGENT = ROOT / "build/mlq/app/release/Moonlight.exe"
NO_WINDOW = 0x08000000


def tree(d: Path) -> dict[str, str]:
    """相对路径 → 散列；文件夹写“夹”。"""
    return {p.relative_to(d).as_posix(): "夹" if p.is_dir() else hashlib.sha256(p.read_bytes()).hexdigest() for p in d.rglob("*")}


def prepare(d: Path) -> None:
    for sub in ("local/资料/深/更深", "local/资料/空文件夹", "remote/停", "remote/断", "remote/消", "remote/完", "back"):
        (d / sub).mkdir(parents=True)
    rnd = random.Random(47)
    (d / "local/大.bin").write_bytes(rnd.randbytes(96 << 20))
    (d / "local/会变.bin").write_bytes(rnd.randbytes(48 << 20))
    (d / "local/空.txt").touch()
    for i in range(300):
        (d / "local/资料" / ("深/更深" if i % 3 else "") / f"第 {i} 张.jpg").write_bytes(rnd.randbytes(rnd.randrange(0, 9000)))
    os.utime(d / "local/大.bin", (1_700_000_000, 1_700_000_000))


def main() -> int:
    build()
    net, proxy, procs, bad, nodes = FakeNet(), Proxy(), [], [], {}
    desktop = "md-files-" + uuid.uuid4().hex[:8]
    desk = u.CreateDesktopW(desktop, None, None, 0, 0x10000000, None)
    work = tempfile.TemporaryDirectory(prefix="meridiandesk-files-")
    d = Path(work.name).resolve()
    data = d / "数据"
    data.mkdir()
    prepare(data)

    def service(name: str) -> tuple[str, str]:
        node = nodes[name] = net.add(name, "alice", "win", logged_in=True)
        s = Path(tempfile.mkdtemp(prefix="svc-", dir=d))
        (s / "settings.json").write_text(json.dumps({"schema_version": 1, "allow_control": True}))
        env = dict(os.environ, MERIDIANDESK_DATA_DIR=str(s), MERIDIANDESK_FAKENET=net.base, MERIDIANDESK_FAKENET_TOKEN=node.token,
                   MERIDIANDESK_INSTALL_ID=str(uuid.uuid4()), MERIDIANDESK_FAKE_OS="win")
        with open(s / "svc.txt", "w", encoding="utf-8") as log:
            procs.append(subprocess.Popen([str(BIN / ("meridiandesk-svc" + EXE))], env=env, stdout=log, stderr=subprocess.STDOUT, creationflags=NO_WINDOW))
        assert until((s / "hostctl.addr").exists, 15), "组网服务没起来"
        time.sleep(0.2)
        return (s / "ipc.addr").read_text().strip(), (s / "hostctl.addr").read_text().strip()

    agent = [None]
    agent_tmp = Path(tempfile.mkdtemp(prefix="agent-", dir=d))

    def start_agent(ipc: str) -> None:
        env = dict(environment(), MERIDIANDESK_IPC=ipc, TEMP=str(agent_tmp), TMP=str(agent_tmp))
        agent[0] = launch(AGENT, desktop, env, " --agent")

    def kill_agent() -> None:
        if agent[0]:
            k.TerminateProcess(agent[0].process, 1)
            k.WaitForSingleObject(agent[0].process, 5000)
            agent[0] = None

    def expect(ok: bool, what: str) -> None:
        print(("ok   " if ok else "FAIL ") + what, flush=True)
        if not ok:
            bad.append(what)

    try:
        exe = compile_test(ROOT / "tools/dev/files_e2e.cpp", d)
        ctl, _ = service("书房电脑")
        host, hostctl = service("客厅电脑")
        proxy.watch(hostctl, HOST + "Commands", {}, lambda m: m.get("kick_client_cert_sha256") and proxy.watch(
            hostctl, HOST + "Kicked", {"client_cert_sha256": m["kick_client_cert_sha256"]}, lambda _: None))
        start_agent(host)
        time.sleep(3)
        devs, events = {}, []
        proxy.watch(ctl, IPC + "WatchDevices", {}, devs.update)
        dev = until(lambda: next((x["id"] for x in devs.get("devices", []) if x["name"] == "客厅电脑" and x.get("can_connect")), None), 15)
        proxy.watch(ctl, IPC + "Connect", {"device_id": dev, "stream_client_cert_sha256": "ab" * 32}, events.append)
        assert until(lambda: any(m.get("grant") for m in events), 15), f"会话没建起来 {events}"
        rid = next(m["request_id"] for m in events if m.get("request_id"))

        def change_source() -> None:
            with open(data / "local/会变.bin", "r+b") as f:
                f.write(b"changed")

        def network_up() -> None:
            node = nodes["客厅电脑"]
            net.update(lambda: (setattr(node, "online", True), setattr(node, "down", False)))

        def end_session() -> None:
            proxy.call(ctl, IPC + "Disconnect", {"request_id": rid})

        steps = {"network-down": lambda: net.cut(nodes["客厅电脑"]), "network-up": network_up, "change-source": change_source, "end-session": end_session}
        test = subprocess.Popen([str(exe), rid, str(data)], env=dict(environment(), MERIDIANDESK_IPC=ctl, QT_QPA_PLATFORM="offscreen"),
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE, encoding="utf-8", errors="replace", creationflags=NO_WINDOW)
        for line in test.stdout:
            print(line, end="", flush=True)
            if line.startswith("@"):
                steps[line[1:].strip()]()
                test.stdin.write("\n")
                test.stdin.flush()
        expect(test.wait(20) == 0, "控制端那一半全过")

        src = tree(data / "local")
        whole = {n: h for n, h in src.items() if n != "会变.bin"}
        expect(tree(data / "remote/收") == whole, f"发送的 {len(whole)} 项逐个一致（含空文件夹）")
        expect(tree(data / "back") == whole, "接收的逐个一致")
        expect(tree(data / "remote/停") == {"大.bin": src["大.bin"]}, "暂停再继续的一致")
        expect(tree(data / "remote/断") == {n: h for n, h in whole.items() if n != "空.txt"}, "中途断网的一致，没有半截和多出来的")
        expect(tree(data / "remote/消") == {"会变.bin": src["会变.bin"]}, "取消的不留；源文件改过后重试传的是新的")
        expect(tree(data / "remote/完") == {}, "会话断开后不留半截")
        expect((data / "remote/收/大.bin").stat().st_mtime == 1_700_000_000, "修改日期保留")
        log = "\n".join(f.read_text(encoding="utf-8", errors="replace") for f in agent_tmp.glob("*.log"))
        expect("大.bin" not in log and "资料" not in log, "后台模式的日志里没有文件名")
    finally:
        kill_agent()
        for p in procs:
            p.kill()
            p.wait(5)
        u.CloseDesktop(desk)
        time.sleep(0.5)
        try:
            work.cleanup()
        except OSError as e:
            print("临时目录没清干净：", e)
    print("FAILED" if bad else "PASS")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
