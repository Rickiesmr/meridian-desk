"""T-R043-1: build and run the syskeys unit test (R-043 system shortcuts follow the pointer).

syskeys.h lives in the moonlight-qt fork and has no SDL/Qt dependency, so it is compiled here on its own with the
MSYS2 UCRT64 g++ and gtest (pacman -S mingw-w64-ucrt-x86_64-gtest), the same toolchain the Sunshine build uses.
Exit code is the test binary's.
"""
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UCRT = os.environ.get("MSYS2_UCRT64", r"C:\msys64\ucrt64")


def main() -> int:
    gxx = os.path.join(UCRT, "bin", "g++.exe")
    if not os.path.exists(gxx):
        print(f"缺 {gxx}：装 MSYS2 UCRT64 的 g++ 和 gtest")
        return 2
    out = os.path.join(tempfile.mkdtemp(prefix="syskeys"), "syskeys_test.exe")
    src = os.path.join(ROOT, "tools", "dev", "syskeys_test.cpp")
    inc = os.path.join(ROOT, "upstream", "moonlight-qt", "app", "streaming", "input")
    env = dict(os.environ, PATH=os.path.join(UCRT, "bin") + os.pathsep + os.environ.get("PATH", ""))
    subprocess.run([gxx, "-std=c++17", "-Wall", "-Wextra", "-Werror", "-I", inc, src, "-o", out,
                    "-lgtest", "-lgtest_main"], check=True, env=env)
    return subprocess.run([out], env=env).returncode


if __name__ == "__main__":
    sys.exit(main())
