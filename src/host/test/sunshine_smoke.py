"""打了 meridiandesk 挂钩的 Sunshine 冒烟测试（K-01 推流授权挂钩，单机能验的部分）。

起一个真实组网服务（测试构建、假组网）和打了补丁的 Sunshine（端口 49989，和本机已装的 Sunshine 分开），验：
1. Sunshine 订阅上 hostctl 指令流；
2. HTTPS 出示的服务端证书就是组网服务下发的那张，HTTP serverinfo 的 uniqueid 是组网服务保存的那个；
3. 证书、私钥没有落盘（配置里的 cert / pkey 路径下没有文件）；
4. 没有放行码的客户端在 TLS 校验处被拒（401），日志里有 meridiandesk 的拒绝记录；
5. 不是本机主人的设备发起 PIN 配对（K-11，R-019）：组网服务 WhoIs 不到本机主人，Sunshine 取消这次配对，不等 PIN；
6. 报给组网服务的显示器带着真实的分辨率和缩放（R-044，只读；显示器都睡着时跳过）；
7. 组网服务退出后 Sunshine 记下指令流断开。
本机主人的 iPhone 输 PIN 配对成功要真 iPhone（假组网的地址不在本机网卡上，WhoIs 不到本人），在 T-R019-3 真机实测里验。
带放行码出画面要 moonlight 一侧的 client-skip-pin 补丁，在 K-01 真机实测里验。

用法（仓库根目录，先 bash tools/build/sunshine.sh）：python -X utf8 src/host/test/sunshine_smoke.py
"""
from __future__ import annotations

import json
import os
import re
import socket
import ssl
import subprocess
import sys
import tempfile
import time
import urllib.parse
import urllib.request
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tests" / "acceptance"))
from fakenet import FakeNet  # noqa: E402
import live  # noqa: E402

MSYS = Path(r"C:\msys64")
SUN = ROOT / "build" / "sunshine" / "sunshine.exe"
PORT = 49989            # Sunshine 的 HTTP 端口；HTTPS 是它减 5（Sunshine 的端口偏移）
HTTPS_PORT = PORT - 5


def wait(cond, timeout: float, what: str):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if cond():
            return
        time.sleep(0.2)
    raise AssertionError("超时：" + what)


def client_cert(d: Path) -> tuple[Path, Path]:
    """生成一张没人认识的客户端证书（模拟没拿到放行码的 moonlight）。"""
    key, crt = d / "client.key", d / "client.crt"
    subprocess.run([str(MSYS / "ucrt64" / "bin" / "openssl.exe"), "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                    "-keyout", str(key), "-out", str(crt), "-days", "1", "-subj", "/CN=NVIDIA GameStream Client"],
                   check=True, capture_output=True)
    return crt, key


def main() -> int:
    live.build()
    work = Path(tempfile.mkdtemp(prefix="meridiandesk-sun-smoke-"))
    net = FakeNet()
    node = net.add("测试电脑", "我", "win", logged_in=True)
    svc_dir = work / "svc"
    svc_dir.mkdir()
    (svc_dir / "settings.json").write_text(json.dumps({"schema_version": 1, "allow_control": True}))
    env = dict(os.environ, MERIDIANDESK_DATA_DIR=str(svc_dir), MERIDIANDESK_FAKENET=net.base, MERIDIANDESK_FAKENET_TOKEN=node.token,
               MERIDIANDESK_INSTALL_ID=str(uuid.uuid4()), MERIDIANDESK_FAKE_OS="win")
    svc = subprocess.Popen([str(live.BIN / ("meridiandesk-svc" + live.EXE))], env=env,
                           stdout=open(work / "svc.txt", "w", encoding="utf-8"), stderr=subprocess.STDOUT)
    sun = None
    ok = False
    try:
        wait(lambda: (svc_dir / "hostctl.addr").exists(), 15, "组网服务起来")
        hostctl = (svc_dir / "hostctl.addr").read_text().strip()
        ident = json.loads((svc_dir / "stream-identity.json").read_text())

        run = work / "sun"
        run.mkdir()
        log = run / "sunshine.log"
        conf = run / "sunshine.conf"
        conf.write_text("\n".join([
            f"port = {PORT}", "sunshine_name = meridiandesk-smoke",
            f"file_state = {(run / 'state.json').as_posix()}",
            f"credentials_file = {(run / 'credentials.json').as_posix()}",
            f"pkey = {(run / 'key.pem').as_posix()}", f"cert = {(run / 'cert.pem').as_posix()}",
            f"file_apps = {(run / 'apps.json').as_posix()}", f"log_path = {log.as_posix()}",
            # 不让它改 NVIDIA 控制面板的全局设置：这里直接杀进程，来不及改回，本机装的推流进程也在用
            "nvenc_opengl_vulkan_on_dxgi = disabled",
            "min_log_level = info", "origin_web_ui_allowed = pc", ""]), encoding="utf-8")
        (run / "apps.json").write_text(json.dumps({"env": {}, "apps": [{"name": "Desktop", "image-path": "desktop.png"}]}))
        senv = dict(os.environ, MERIDIANDESK_HOSTCTL="http://" + hostctl,
                    PATH=str(MSYS / "ucrt64" / "bin") + os.pathsep + os.environ["PATH"])
        started = time.monotonic()
        sun = subprocess.Popen([str(SUN), str(conf)], env=senv, cwd=str(SUN.parent),  # 着色器等资源按工作目录找
                               stdout=open(work / "sun-stdout.txt", "w", encoding="utf-8", errors="replace"),
                               stderr=subprocess.STDOUT)
        text = lambda: log.read_text(encoding="utf-8", errors="replace") if log.exists() else ""  # noqa: E731

        wait(lambda: "指令流已订阅" in text(), 120, "Sunshine 订阅上 hostctl 指令流")
        print("1 订阅上指令流：通过")

        def https_up():
            try:
                socket.create_connection(("127.0.0.1", HTTPS_PORT), 1).close()
                return True
            except OSError:
                return False
        wait(https_up, 60, "Sunshine HTTPS 端口打开")
        ready = time.monotonic() - started
        # 端口开之前别的电脑连过来只会超时（bugfix.md 2026-12-28）。没装虚拟手柄驱动时原来要多等 23 秒（补丁 no-broker-wait）
        assert ready < 15, f"从启动到能连用了 {ready:.1f} 秒"
        print(f"  从启动到能连：{ready:.1f} 秒")
        pem = ssl.get_server_certificate(("127.0.0.1", HTTPS_PORT))
        der = lambda p: ssl.PEM_cert_to_DER_cert(p)  # noqa: E731
        assert der(pem) == der(ident["cert_pem"]), "HTTPS 出示的证书不是组网服务下发的那张"
        info = urllib.request.urlopen(f"http://127.0.0.1:{PORT}/serverinfo", timeout=5).read().decode()
        uid = re.search(r"<uniqueid>([^<]+)</uniqueid>", info).group(1)
        assert uid == ident["unique_id"], f"uniqueid 不对：{uid}"
        print("2 证书和 uniqueid 来自组网服务：通过")

        assert not (run / "key.pem").exists() and not (run / "cert.pem").exists(), "证书或私钥落盘了"
        print("3 证书和私钥没有落盘：通过")

        crt, key = client_cert(work)
        ctx = ssl.create_default_context()
        ctx.check_hostname, ctx.verify_mode = False, ssl.CERT_NONE
        ctx.load_cert_chain(str(crt), str(key))
        body = urllib.request.urlopen(f"https://127.0.0.1:{HTTPS_PORT}/serverinfo", context=ctx, timeout=5).read().decode()
        assert 'status_code="401"' in body, "没有放行码却没被拒：" + body[:200]
        wait(lambda: "meridiandesk: TLS 被拒" in text(), 5, "日志里的拒绝记录")
        print("4 没有放行码在 TLS 校验处被拒：通过")

        q = urllib.parse.urlencode({"uniqueid": "0123456789ABCDEF", "devicename": "iPhone", "updateState": 1,
                                    "phrase": "getservercert", "salt": "00" * 16, "clientcert": crt.read_bytes().hex()})
        body = urllib.request.urlopen(f"http://127.0.0.1:{PORT}/pair?{q}", timeout=10).read().decode()
        assert "<paired>0</paired>" in body and "cancelled" in body, "不是本机主人发起的配对没被取消：" + body[:200]
        wait(lambda: "不是本机主人的设备发起配对" in text(), 5, "日志里的取消记录")
        print("5 不是本机主人的设备发起 PIN 配对被取消：通过")

        wait(lambda: "已回报显示器" in text(), 15, "Sunshine 报显示器")
        shown = re.search(r"已回报显示器 (\d+) 块(.*)", text())
        if shown[1] == "0":
            print("6 显示器清单：没有亮着的显示器，跳过")
        else:
            assert re.match(r"：1(（主）)? [1-9]\d+×[1-9]\d+ 缩放 (\d+%|读不出)", shown[2]), "显示器清单不对：" + shown[0]
            print("6 " + shown[0] + "：通过")

        svc.kill()
        wait(lambda: "指令流断开" in text(), 15, "Sunshine 记下指令流断开")
        print("7 组网服务退出后指令流断开：通过")
        ok = True
    except AssertionError as e:
        print("失败：", e)
        if (work / "sun" / "sunshine.log").exists():
            print((work / "sun" / "sunshine.log").read_text(encoding="utf-8", errors="replace")[-3000:])
    finally:
        for p in (sun, svc):
            if p and p.poll() is None:
                p.kill()
        net.close()
    print("Sunshine 冒烟测试：" + ("通过" if ok else "失败"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
