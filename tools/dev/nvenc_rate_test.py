"""T-R045-4（NVENC 那一半）：推流中改码率的真编码测试（R-045，Sunshine 补丁 live-bitrate）。先跑 tools/build/sunshine.sh。

编 nvenc_rate_test.cpp，和 build/sunshine 里编好的推流进程目标文件链在一起（只换掉它的 main），所以跑的就是要发布的那份代码：
1. nvenc：4K 60 帧的 HEVC（加 --all 时再跑 H.264、AV1），63000 -> 40000 -> 20000 -> 63000，每段 2 秒。
   要求每段平均帧大小按码率的比例变（误差 20% 以内）、5 帧以内跟上、整段码流能解开、解出来的帧数一个不少；
   改码率的同时报丢了两帧，把那几帧去掉后照样能一路解下去。
2. software：不能在线改的编码器走“只重建编码器”。屏幕一直不动，改完码率以后解出来的画面亮度要和之前一样，不能变黑。

解码用 ffmpeg（PATH 里的，或环境变量 FFMPEG）；没有就跳过解码那几条并说明。没有 NVIDIA 显卡时跳过第 1 项。
不截屏、不开窗口，占用显卡编码器十来秒。
用法（仓库根目录）：python -X utf8 tools/dev/nvenc_rate_test.py [--all]
"""
from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "build" / "sunshine"
UCRT = Path(os.environ.get("MSYS2_UCRT64", r"C:\msys64\ucrt64"))
ENV = dict(os.environ, PATH=str(UCRT / "bin") + os.pathsep + os.environ["PATH"])
CPP = ROOT / "tools" / "dev" / "nvenc_rate_test.cpp"


def compile_flags() -> str:
    """编 video.cpp 用的参数（头文件路径、编译定义），去掉编译器和输出。写进 @ 参数文件交给 g++，引号由它自己认。"""
    for entry in json.loads((BUILD / "compile_commands.json").read_text(encoding="utf-8")):
        if entry["file"].replace("\\", "/").endswith("/sunshine/src/video.cpp"):
            return entry["command"].split(" ", 1)[1].split(" -o ", 1)[0]
    raise SystemExit("compile_commands.json 里没有 video.cpp，先跑 tools/build/sunshine.sh")


def link_inputs() -> list[str]:
    """推流进程的全部目标文件和库，照 build.ninja 里 sunshine.exe 那一段，换掉 main.cpp。"""
    text = (BUILD / "build.ninja").read_text(encoding="utf-8")
    block = text[text.index("\nbuild sunshine.exe:"):]
    block = block[:block.index("\n\n")]
    fix = lambda s: s.replace("$:", ":").replace("$ ", " ")  # noqa: E731
    objects = fix(block.splitlines()[1].split("Release ", 1)[1].split(" | ")[0]).split()
    libs = fix(re.search(r"LINK_LIBRARIES = (.*)", block)[1]).split()
    return [o for o in objects if not o.endswith("/src/main.cpp.obj")] + libs


def build(work: Path) -> Path:
    obj, exe = work / "t.obj", work / "nvenc_rate_test.exe"
    gxx = str(UCRT / "bin" / "g++.exe")
    flags = work / "flags.rsp"
    flags.write_text(compile_flags(), encoding="utf-8")
    subprocess.run([gxx, f"@{flags}", "-c", str(CPP), "-o", str(obj)], cwd=BUILD, env=ENV, check=True)
    rsp = work / "link.rsp"
    rsp.write_text(" ".join([f'"{obj.as_posix()}"', *link_inputs()]), encoding="utf-8")
    subprocess.run([gxx, "-static", "-Wl,--gc-sections", "-L", str(UCRT / "lib"), f"@{rsp}", "-o", str(exe)],
                   cwd=BUILD, env=ENV, check=True)
    return exe


def results(stdout: str) -> str:
    """测试程序自己打的结果行；推流进程的日志也写到标准输出，那些带时间戳。"""
    return "\n".join(l for l in stdout.splitlines() if l and not l.startswith("["))


def decode(ffmpeg: str, stream: Path, fmt: str, metadata: bool) -> tuple[int, list[float], str]:
    """整段解一遍：返回解出来的帧数、每帧平均亮度（要时）、ffmpeg 报的错。"""
    vf = ["-vf", "signalstats,metadata=print:key=lavfi.signalstats.YAVG:file=-"] if metadata else []
    r = subprocess.run([ffmpeg, "-hide_banner", "-nostats", "-loglevel", "warning", "-err_detect", "explode",
                        "-probesize", "50M", "-f", fmt, "-i", str(stream),
                        *vf, "-fps_mode", "passthrough", "-progress", "pipe:2", "-f", "null", "-"],
                       capture_output=True, text=True, encoding="utf-8", errors="replace",
                       creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    frames = [int(n) for n in re.findall(r"^frame=\s*(\d+)", r.stderr, re.M)]
    luma = [float(v) for v in re.findall(r"YAVG=([\d.]+)", r.stdout)]
    progress = re.compile(r"^(\w+=.*|)$")
    errors = "\n".join(l for l in r.stderr.splitlines() if not progress.match(l))
    return (frames[-1] if frames else 0), luma, errors


def main() -> int:
    if not (BUILD / "sunshine.exe").exists():
        print("先跑 tools/build/sunshine.sh")
        return 2
    ffmpeg = os.environ.get("FFMPEG") or shutil.which("ffmpeg")
    if not ffmpeg:
        print("没有 ffmpeg：解码核对跳过")
    work = Path(tempfile.mkdtemp(prefix="nvenc-rate-"))
    ok = True
    try:
        exe = build(work)
        for codec, fmt in [("hevc", "hevc")] + ([("h264", "h264"), ("av1", "obu")] if "--all" in sys.argv else []):
            stream = work / f"nvenc.{codec}"
            r = subprocess.run([str(exe), "nvenc", codec, str(stream)], cwd=ROOT / "build" / "sunshine", env=ENV,
                               capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=60)
            print(f"== NVENC {codec}\n{results(r.stdout)}")
            print("\n".join(l for l in Path(str(stream) + ".log").read_text(encoding="utf-8", errors="replace").splitlines()
                            if "meridiandesk: bitrate" in l or "created encoder" in l or "Error" in l))
            if r.returncode == 3:
                continue
            passed = r.returncode == 0
            if ffmpeg and stream.exists():
                packets, lost = (int(re.search(rf"{k} (\d+)", r.stdout)[1]) for k in ("PACKETS", "LOST"))
                for name, path, expected in [("完整", stream, packets), ("去掉丢的帧", Path(str(stream) + ".lossy"), packets - lost)]:
                    frames, _, errors = decode(ffmpeg, path, fmt, False)
                    print(f"解码（{name}）：{frames} 帧 / {expected} 个包，错误：{errors or '无'}")
                    passed = passed and frames == expected and not errors
                _, _, errors = decode(ffmpeg, Path(str(stream) + ".broken"), fmt, False)
                print(f"反例（少一帧、没报作废）：{errors.splitlines()[0] if errors else '解码器没报错，上一条证明不了什么'}")
            print("通过" if passed else "失败")
            ok = ok and passed

        stream = work / "software.h264"
        r = subprocess.run([str(exe), "software", str(stream)], cwd=ROOT / "build" / "sunshine", env=ENV,
                           capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=60)
        print(f"== 软件编码，重建编码器\n{results(r.stdout)}")
        passed = r.returncode == 0
        if ffmpeg and passed:
            _, luma, errors = decode(ffmpeg, stream, "h264", True)
            changed = int(re.search(r"CHANGED_AT (\d+)", r.stdout)[1])
            before, after = luma[changed - 1], luma[changed + 1:]
            print(f"改之前亮度 {before:.1f}，改之后 {min(after):.1f}～{max(after):.1f}，错误：{errors or '无'}")
            passed = not errors and before > 60 and all(abs(v - before) < 3 for v in after)
        print("通过" if passed else "失败")
        ok = ok and passed
    finally:
        if "--keep" in sys.argv:
            print("留着：", work)
        else:
            shutil.rmtree(work, ignore_errors=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
