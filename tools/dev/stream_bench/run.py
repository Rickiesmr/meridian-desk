"""推流台架（R-045）：真的推流进程和收流库，在模拟的限速线路上、或到一台 Mac 的真线路上跑一段，看画面卡不卡、码率定得对不对。

例：python tools/dev/stream_bench/run.py                         默认：2026-12-22 量到的限速线路，4K 60 帧，自动码率
    python tools/dev/stream_bench/run.py --mode fixed            一直用 80 兆，对照
    python tools/dev/stream_bench/run.py --line 10:20,25:54.4    第 10 秒线路掉到 20 兆，第 25 秒恢复
    python tools/dev/stream_bench/run.py --mac 用户@地址          真线路，接收端在那台 Mac 上（要能 ssh 免密码，Mac 上编过包）
场景 --scene：s 静止、t 滚动文字、v 整屏大动、p 整屏平移，后面是秒数，循环；从推流进程开始采集算起，比接收端早一两秒，分段的数是大概的。
先要有正式构建（tools/build/sunshine.sh、moonlight.cmd）；改过代码加 --rebuild。结果在 build/stream_bench/<名字>/。
不截屏、不碰已装的软件；会占用显卡编码器，真线路会占满带宽，一次别超过一分钟。
"""
import argparse
import glob
import io
import os
import subprocess
import sys
import tarfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
R = HERE.parents[2]
B = R / "build" / "stream_bench"
COMMON = R / "upstream/moonlight-qt/moonlight-common-c"
NAMES = {"s": "静止", "t": "滚动文字", "v": "整屏大动", "p": "整屏平移"}


def build_client() -> None:
    vcvars = glob.glob(r"C:\Program Files\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat")[0]
    lib = R / "build/mlq/moonlight-common-c/release/moonlight-common-c.lib"
    libs = R / "upstream/moonlight-qt/libs/windows/lib/x64"
    script = B / "client.cmd"
    script.write_text(f"""@echo off
call "{vcvars}" >nul || exit /b 1
cl /nologo /std:c++17 /EHsc /O2 /MD /utf-8 /DHAS_SOCKLEN_T /I"{COMMON}" /I"{COMMON}\\moonlight-common-c\\src" /I"{COMMON}\\moonlight-common-c\\enet\\include" /I"{R}\\src\\app\\session" "{HERE}\\client.cpp" "{R}\\src\\app\\session\\ratecontrol.cpp" /Fe:client.exe /link "{lib}" "{libs}\\libcrypto.lib" ws2_32.lib winmm.lib qwave.lib iphlpapi.lib user32.lib advapi32.lib || exit /b 2
copy /y "{libs}\\libcrypto-3-x64.dll" . >nul
""", encoding="mbcs")
    subprocess.run(["cmd", "/c", str(script)], cwd=B, check=True)


def build_mac(target: str) -> None:
    """把接收端的源码送到 Mac 的 ~/stream_bench 编；收流库用它上次打包留下的（~/md-build/meridian-desk），我们改过的文件用现在的。"""
    env = dict(os.environ, GOOS="darwin", GOARCH="arm64", CGO_ENABLED="0")
    subprocess.run(["go", "build", "-o", str(B / "tun"), str(HERE / "tun" / "tun.go")], cwd=R / "src/svc", env=env, check=True)
    pack = io.BytesIO()
    with tarfile.open(fileobj=pack, mode="w") as t:
        for f in [B / "tun", HERE / "client.cpp", *(R / "src/app/session").glob("ratecontrol.*"), *COMMON.glob("meridiandesk_*.[ch]")]:
            data = f.read_bytes()
            if f.suffix:
                data = data.replace(b"\r\n", b"\n")
            info = tarfile.TarInfo(f.name)
            info.size, info.mode = len(data), 0o755
            t.addfile(info, io.BytesIO(data))
    script = """set -e
mkdir -p ~/stream_bench; cd ~/stream_bench; tar xf -
R=~/md-build/meridian-desk; L=$R/upstream/moonlight-qt/moonlight-common-c/moonlight-common-c; O=$(ls -d ~/md-build/deps-*/openssl | tail -1)
I="-I. -I$L/src -I$L/enet/include -I$L/nanors -I$L/nanors/deps -I$L/nanors/deps/obl -I$O/include"
for f in meridiandesk_*.c; do clang -O2 -w -DHAS_SOCKLEN_T -DLC_DARWIN -DNDEBUG $(echo $I) -c $f; done
clang++ -std=c++17 -O2 -w -DHAS_SOCKLEN_T -DLC_DARWIN $(echo $I) client.cpp ratecontrol.cpp meridiandesk_*.o $R/build/mac/mlq/moonlight-common-c/libmoonlight-common-c.a $O/lib/libcrypto.a -o client"""
    subprocess.run(["ssh", "-o", "BatchMode=yes", target, f"bash -c '{script}'"], input=pack.getvalue(), check=True)


def report(folder: Path, scene: str, verbose: bool) -> None:
    frames, ticks = [], []
    for line in (folder / "client.txt").read_text(encoding="utf-8", errors="replace").splitlines():
        p = line.split(",")
        if p[0] == "F":
            frames.append((float(p[1]), int(p[2]), int(p[3]), int(p[4])))
        elif p[0] == "T":
            ticks.append((float(p[1]), int(p[9])))
        elif p[0] in ("X", "E", "S") or "stable" in line or "live bitrate" in line:
            print(line)
    if len(frames) < 2:
        sys.exit("没有收到画面，看 " + str(folder))

    def row(a: float, b: float, label: str) -> None:
        f = [x for x in frames if a <= x[0] < b]
        before = max((x[1] for x in frames if x[0] < a), default=frames[0][1] - 1)
        sent = max((x[1] for x in f), default=before) - before
        # 跨过段边界的停顿，落在哪段算哪段的；没到的帧算在恢复的那一段
        gaps = [min(y[0], b) - max(x[0], a) for x, y in zip(frames, frames[1:]) if y[0] > a and x[0] < b]
        rates = [r for t, r in ticks if a <= t < b and r]
        print(f"{label:<8} 每秒能看到 {len(f) / (b - a):5.1f} 帧（到齐 {100 * len(f) / max(sent, 1):5.1f}%），最长停 {max(gaps) * 1000:5.0f} 毫秒，"
              f"停过 100 毫秒以上的共 {sum(g for g in gaps if g > 0.1):4.1f} 秒，关键帧 {sum(x[2] for x in f):2d}，"
              f"收到 {sum(x[3] for x in f) * 8 / (b - a) / 1e6:5.1f} 兆" + (f"，目标 {sum(rates) / len(rates) / 1000:5.1f}" if rates else ""))

    start, end = frames[0][0], frames[-1][0]
    if verbose:
        parts = [(p[0], float(p[1:])) for p in scene.split(",")]
        t, i = start, 0
        while t < end:
            kind, secs = parts[i % len(parts)]
            row(t, min(t + secs, end), NAMES[kind])
            t, i = t + secs, i + 1
    row(start, end, "全程")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--name", default="last")
    ap.add_argument("--scene", default="s4,t6,v8,s3,p6,v4")
    ap.add_argument("--mode", choices=("auto", "fixed"), default="auto")
    ap.add_argument("--mbps", default="54.4")
    ap.add_argument("--burst", default="9000")
    ap.add_argument("--line", default="")
    ap.add_argument("--kbps", default="80000")
    ap.add_argument("--start", default="0", help="上次记住的线路上限，0 = 没见过")
    ap.add_argument("--fps", default="60")
    ap.add_argument("--codec", choices=("hevc", "h264"), default="hevc")
    ap.add_argument("--secs", default="32")
    ap.add_argument("--mac", default="")
    ap.add_argument("--rebuild", action="store_true")
    o = ap.parse_args()
    B.mkdir(parents=True, exist_ok=True)
    if o.rebuild or not (B / "sunshine.exe").exists():
        subprocess.run([sys.executable, str(HERE / "make_host.py")], check=True)
    if o.rebuild or not (B / "bench.exe").exists():
        subprocess.run(["go", "build", "-o", str(B / "bench.exe"), str(HERE / "bench.go")], cwd=R / "src/svc", check=True)
    if o.mac:
        build_mac(o.mac)
    elif o.rebuild or not (B / "client.exe").exists():
        build_client()
    work = B / o.name
    run = subprocess.run([str(B / "bench.exe"), "-sunshine", str(B / "sunshine.exe"), "-client", str(B / "client.exe"), "-dir", str(R / "build/sunshine"),
                          "-work", str(work), "-real", o.mac, "-mbps", o.mbps, "-burst", o.burst, "-line", o.line, "-mode", o.mode, "-kbps", o.kbps,
                          "-start", o.start, "-fps", o.fps, "-codec", o.codec, "-secs", o.secs], env=dict(os.environ, MD_SCENE=o.scene))
    report(work, o.scene, True)
    return run.returncode


if __name__ == "__main__":
    sys.exit(main())
