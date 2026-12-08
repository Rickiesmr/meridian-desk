"""实验 E5：同账号免 PIN 的推流授权挂钩能不能按设计工作（specs/001-一体化远控/design.md「请求控制和放行」）。

在这一台 Windows 上起一个打了实验补丁的 Sunshine（端口 49989 起，和本机已装的 Sunshine 分开），
再用打了补丁的 Moonlight 以“没配对过”的身份连它，逐条验证：
  1. 没有放行码：TLS 阶段就被拒，开不了流；
  2. 带有效放行码：放行、出画面，放行码用掉、会话绑定（证书指纹，组网地址）；
  3. 会话中不带放行码再开流（模拟调画质、断网重连）：放行；
  4. 会话中换一个客户端证书：拒绝；
  5. 会话中同一证书换个地址：拒绝；
  6. 会话结束后重用旧放行码：拒绝；
  7. 新放行码：放行。
结果写进 experiments/E5/result.md。用法：python experiments/E5/run_e5.py
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
RUN = Path(__file__).parent / "run"
SUN_EXE = ROOT / "build/sunshine/sunshine.exe"
MLQ_EXE = ROOT / "build/mlq/app/release/Moonlight.exe"
GRANTS = RUN / "grants.txt"
SUN_LOG = RUN / "sunshine.log"
TAILNET = sys.argv[1] if len(sys.argv) > 1 else "100.92.200.104"  # 本机组网地址
OTHER = sys.argv[2] if len(sys.argv) > 2 else "127.0.0.1"  # 换一个地址连（源地址变成回环）
PORT = 49989
RUN_ID = time.strftime("%H%M%S")  # 每次实验用新的 Moonlight 便携目录：实验版 Sunshine 不保存 uniqueid，旧记录会对不上


def write_grants(lines):
    GRANTS.write_text("".join(l + "\n" for l in lines), encoding="utf-8")


def sun_log_from(pos):
    return SUN_LOG.read_text(encoding="utf-8", errors="replace")[pos:]


def sun_pos():
    return len(SUN_LOG.read_text(encoding="utf-8", errors="replace")) if SUN_LOG.exists() else 0


def moonlight(ident, addr, grant=None, seconds=18, res="1920x1080"):
    """以 ident（便携目录名）身份开流 seconds 秒后结束，返回 (Moonlight 日志, Sunshine 新日志)。"""
    d = RUN / f"mlq{ident}-{RUN_ID}"
    d.mkdir(exist_ok=True)
    (d / "portable.dat").touch()
    env = dict(os.environ)
    env["ONEDESK_SERVER_CERT"] = str(RUN / "cert.pem")
    env.pop("ONEDESK_GRANT", None)
    if grant:
        env["ONEDESK_GRANT"] = grant
    logf = d / f"stderr-{int(time.time())}.log"
    pos = sun_pos()
    fh = open(logf, "wb")
    p = subprocess.Popen([str(MLQ_EXE), "stream", f"{addr}:{PORT}", "Desktop", "--resolution", res, "--fps", "30", "--display-mode", "windowed"],
                         cwd=d, env=env, stdout=fh, stderr=fh)
    time.sleep(seconds)
    subprocess.run(["taskkill", "/F", "/T", "/PID", str(p.pid)], capture_output=True)
    time.sleep(2)
    fh.close()
    mlog = logf.read_text(encoding="utf-8", errors="replace")
    return mlog, sun_log_from(pos)


def e5_lines(slog):
    return [l.split("ONEDESK_E5", 1)[1].strip() for l in slog.splitlines() if "ONEDESK_E5" in l]


def streamed(slog):
    return "CLIENT CONNECTED" in slog or "New streaming session started" in slog


def main():
    RUN.mkdir(exist_ok=True)
    write_grants([])
    for f in ("sunshine.log",):
        (RUN / f).unlink(missing_ok=True)
    env = dict(os.environ, ONEDESK_E5_GRANTS=str(GRANTS))
    sun = subprocess.Popen([str(SUN_EXE), str(RUN / "sunshine.conf")], cwd=SUN_EXE.parent, env=env,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    results = []
    try:
        for _ in range(90):
            time.sleep(1)
            if (RUN / "cert.pem").exists() and SUN_LOG.exists() and "they are not relevant" in SUN_LOG.read_text(encoding="utf-8", errors="replace"):
                break
        time.sleep(3)

        def case(name, expect_stream, ident, addr, grant=None, res="1920x1080", note=""):
            mlog, slog = moonlight(ident, addr, grant, res=res)
            got = streamed(slog)
            ok = got == expect_stream
            results.append((name, expect_stream, got, ok, e5_lines(slog), note))
            print(("通过" if ok else "不符"), name, "出画面" if got else "没出画面", *e5_lines(slog)[-3:], sep="\n  ")
            return mlog

        # 先拿到客户端 A、B 的证书指纹（ipc.ConnectRequest 里由主界面报）
        case("1 没有放行码，开不了流", False, "A", TAILNET)
        m = re.search(r"tls fp=([0-9a-f]{64}) addr=(\S+)", results[-1][4][-1])
        fp_a, addr_a = m.group(1), m.group(2)  # 同一台电脑连自己时源地址由系统选，按推流进程实际看到的地址发放行码
        _, slog_b = moonlight("B", TAILNET, seconds=10)
        fp_b = re.search(r"tls fp=([0-9a-f]{64})", slog_b).group(1)

        write_grants([f"{fp_a} {addr_a} tok1"])
        case("2 带有效放行码，出画面", True, "A", TAILNET, "tok1")
        case("3 会话中不带放行码再开流（调画质 / 重连），放行", True, "A", TAILNET, None, res="1280x720")
        case("4 会话中换一个客户端证书，拒绝", False, "B", TAILNET, "tok1", note=f"B 指纹 {fp_b[:12]}")
        case("5 会话中同一证书换个地址，拒绝", False, "A", OTHER, None)
        write_grants([f"{fp_a} {addr_a} tok1", "end"])
        case("6 会话结束后重用旧放行码，拒绝", False, "A", TAILNET, "tok1")
        write_grants([f"{fp_a} {addr_a} tok1", f"{fp_a} {addr_a} tok2"])
        case("7 新放行码，出画面", True, "A", TAILNET, "tok2")
    finally:
        subprocess.run(["taskkill", "/F", "/T", "/PID", str(sun.pid)], capture_output=True)

    out = ["# 实验 E5 结果", "", f"时间：{time.strftime('%Y-%m-%d %H:%M')}；组网地址 {TAILNET}，另一个地址 {OTHER}；端口 {PORT}。", "",
           "| 用例 | 期望 | 实际 | 结论 | 推流进程的授权日志 |", "|---|---|---|---|---|"]
    for name, exp, got, ok, lines, note in results:
        log = "<br>".join(l.replace("|", "\\|") for l in lines[-4:]) + (f"<br>{note}" if note else "")
        out.append(f"| {name} | {'出画面' if exp else '没出画面'} | {'出画面' if got else '没出画面'} | {'通过' if ok else '不符'} | {log} |")
    (Path(__file__).parent / "result.md").write_text("\n".join(out) + "\n", encoding="utf-8")
    print("全部通过" if all(r[3] for r in results) else "有不符")


if __name__ == "__main__":
    main()
