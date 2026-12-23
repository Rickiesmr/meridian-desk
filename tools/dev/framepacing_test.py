"""T-R045-3：编译并运行按显示器刷新放帧的规则单测（moonlight-qt 补丁 frame-pacing，R-045）。

framepacing.h 不带 SDL、Qt，直接从 upstream/moonlight-qt 拿来编；工具链同 syskeys_test.py：MSYS2 UCRT64 的 g++ 和 gtest。
实测的到达时刻在 specs/001-一体化远控/evidence/smooth-scale-1222/traces/，先抄到临时目录：那个路径有中文，
MinGW 的 ifstream 按本机代码页开文件，换一台电脑就打不开。退出码就是测试程序的退出码。
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UCRT = os.environ.get("MSYS2_UCRT64", r"C:\msys64\ucrt64")
TRACES = os.path.join(ROOT, "specs", "001-一体化远控", "evidence", "smooth-scale-1222", "traces")


def main() -> int:
    gxx = os.path.join(UCRT, "bin", "g++.exe")
    if not os.path.exists(gxx):
        print(f"缺 {gxx}：装 MSYS2 UCRT64 的 g++ 和 gtest")
        return 2
    work = tempfile.mkdtemp(prefix="framepacing")
    traces = shutil.copytree(TRACES, os.path.join(work, "traces"))
    out = os.path.join(work, "framepacing_test.exe")
    header = os.path.join(ROOT, "upstream", "moonlight-qt", "app", "streaming", "video", "ffmpeg-renderers", "pacer")
    env = dict(os.environ, PATH=os.path.join(UCRT, "bin") + os.pathsep + os.environ.get("PATH", ""))
    subprocess.run([gxx, "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-I", header,
                    os.path.join(ROOT, "tools", "dev", "framepacing_test.cpp"), "-o", out, "-lgtest"], check=True, env=env)
    return subprocess.run([out, traces, *sys.argv[1:]], env=env).returncode


if __name__ == "__main__":
    sys.exit(main())
