"""T-R045-1：编译并运行自动码率规则的单测（src/app/session/ratecontrol.*，R-045）。

规则不带 Qt，单独编；工具链同 syskeys_test.py：MSYS2 UCRT64 的 g++ 和 gtest。参数原样交给测试程序：
--gtest_filter=... 只跑一部分，--trace 打印每秒的码率和丢包。退出码就是测试程序的退出码。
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
    out = os.path.join(tempfile.mkdtemp(prefix="ratecontrol"), "ratecontrol_test.exe")
    session = os.path.join(ROOT, "src", "app", "session")
    env = dict(os.environ, PATH=os.path.join(UCRT, "bin") + os.pathsep + os.environ.get("PATH", ""))
    subprocess.run([gxx, "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-I", session,
                    os.path.join(ROOT, "tools", "dev", "ratecontrol_test.cpp"), os.path.join(session, "ratecontrol.cpp"),
                    "-o", out, "-lgtest"], check=True, env=env)
    traces = os.path.join(ROOT, "tools", "dev", "ratecontrol_traces")  # 真线路上录的丢包，见 ratecontrol_test.cpp 的 scatteredLoss
    return subprocess.run([out, f"--traces={traces}", *sys.argv[1:]], env=env).returncode


if __name__ == "__main__":
    sys.exit(main())
