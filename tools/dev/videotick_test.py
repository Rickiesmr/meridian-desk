"""T-R045-2：编译并运行收包计数的单测（moonlight 补丁 video-ticks，R-045）。

被测的是 upstream/moonlight-qt/moonlight-common-c/meridiandesk_rtpvideo.c，它把上游的 RtpVideoQueue.c 整个 include 进来，
所以这里连同 nanors（冗余算法）一起编，其余上游函数由测试给替身。工具链同 syskeys_test.py：MSYS2 UCRT64 的 gcc、g++ 和 gtest。
退出码就是测试程序的退出码。
"""
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
UCRT = os.environ.get("MSYS2_UCRT64", r"C:\msys64\ucrt64")


def main() -> int:
    gcc, gxx = (os.path.join(UCRT, "bin", n) for n in ("gcc.exe", "g++.exe"))
    if not os.path.exists(gxx):
        print(f"缺 {gxx}：装 MSYS2 UCRT64 的 g++ 和 gtest")
        return 2
    outer = os.path.join(ROOT, "upstream", "moonlight-qt", "moonlight-common-c")
    inner = os.path.join(outer, "moonlight-common-c")
    tmp = tempfile.mkdtemp(prefix="videotick")
    env = dict(os.environ, PATH=os.path.join(UCRT, "bin") + os.pathsep + os.environ.get("PATH", ""))
    includes = [f"-I{p}" for p in (outer, os.path.join(inner, "src"), os.path.join(inner, "enet", "include"),
                                   os.path.join(inner, "nanors"), os.path.join(inner, "nanors", "deps"),
                                   os.path.join(inner, "nanors", "deps", "obl"))]
    # 被测文件开警告；nanors 是第三方代码，不管它的警告
    jobs = [[gcc, "-std=gnu11", "-O1", "-Wall", "-Wextra", "-Wno-unused-parameter", "-DHAS_SOCKLEN_T",
             "-c", os.path.join(outer, "meridiandesk_rtpvideo.c"), "-o", os.path.join(tmp, "rtpvideo.o")],
            [gcc, "-std=gnu11", "-O1", "-w", "-c", os.path.join(inner, "nanors", "rs.c"), "-o", os.path.join(tmp, "rs.o")],
            *[[gcc, "-std=gnu11", "-O1", "-w", "-c", os.path.join(inner, "nanors", "deps", "obl", f"{n}.c"),
               "-o", os.path.join(tmp, f"{n}.o")] for n in ("oblas_common", "oblas_lite")],
            [gxx, "-std=c++17", "-O1", "-Wall", "-Wextra", "-DHAS_SOCKLEN_T",
             "-c", os.path.join(ROOT, "tools", "dev", "videotick_test.cpp"), "-o", os.path.join(tmp, "test.o")]]
    procs = [subprocess.Popen(j[:1] + includes + j[1:], env=env) for j in jobs]
    if any([p.wait() for p in procs]):
        return 1
    out = os.path.join(tmp, "videotick_test.exe")
    subprocess.run([gxx, *(os.path.join(tmp, o) for o in ("test.o", "rtpvideo.o", "rs.o", "oblas_common.o", "oblas_lite.o")), "-o", out,
                    "-lgtest", "-lgtest_main", "-lws2_32"], check=True, env=env)
    return subprocess.run([out, *sys.argv[1:]], env=env).returncode


if __name__ == "__main__":
    sys.exit(main())
