"""T-R045-3：真的 Pacer 跑几秒：真实的显示器刷新信号、真的线程，只有画面是假的（不显示窗口，R-045 补丁 frame-pacing）。

规则本身在 framepacing_test.py 里用录下来的到达时刻测；这里看线程和等待：信号有没有漏、帧有没有泄漏、最后一帧画没画、
停顿之后一起到的帧会不会占掉解码器的缓冲。
要一台开着的显示器，锁屏时没有刷新信号，会走“来一帧画一帧”那条路（输出 no refresh signal）。
用 MSVC 和编主界面同一套 Qt、SDL、FFmpeg；先编过一次主界面（tools/build/moonlight.cmd）才有依赖。
用法：pacer_smoke.py [抖动毫秒 [秒数]]。退出码 0 = 全过。
"""
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
QT = r"C:\Qt\6.11.3\msvc2022_64"
VCVARS = r"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"


def main() -> int:
    ml = os.path.join(ROOT, "upstream", "moonlight-qt")
    app = os.path.join(ml, "app")
    libs = os.path.join(ml, "libs", "windows")
    pacer = os.path.join(app, "streaming", "video", "ffmpeg-renderers", "pacer")
    work = tempfile.mkdtemp(prefix="pacersmoke")
    includes = [app, os.path.join(ml, "moonlight-common-c"), os.path.join(ml, "moonlight-common-c", "moonlight-common-c", "src"),
                os.path.join(libs, "include", "x64"), os.path.join(libs, "include", "x64", "SDL2"), os.path.join(libs, "include"),
                os.path.join(QT, "include"), *(os.path.join(QT, "include", m) for m in ("QtCore", "QtGui", "QtQml", "QtNetwork", "QtQuick"))]
    # wd4005：Qt 和 SDL 的头都定义 __SSE__，和我们无关
    options = ["/nologo", "/std:c++17", "/Zc:__cplusplus", "/permissive-", "/utf-8", "/EHsc", "/O2", "/MD", "/W3", "/wd4005", "/DUNICODE", "/D_UNICODE",
               "/DHAVE_FFMPEG", "/DSDL_MAIN_HANDLED", *(f'/I"{d}"' for d in includes),
               *(f'"{f}"' for f in (os.path.join(ROOT, "tools", "dev", "pacer_smoke.cpp"), os.path.join(pacer, "pacer.cpp"),
                                    os.path.join(pacer, "dxvsyncsource.cpp"))),
               f'/Fo"{work}\\\\"', f'/Fe"{work}\\pacer_smoke.exe"', f'"{QT}\\lib\\Qt6Core.lib"',
               *(f'"{libs}\\lib\\x64\\{name}.lib"' for name in ("SDL2", "avutil")), "user32.lib", "gdi32.lib"]
    # 命令行太长会超过 cmd 的上限，写进响应文件
    response = os.path.join(work, "cl.rsp")
    with open(response, "w", encoding="utf-8-sig") as f:
        f.write("\n".join(options))
    # 目录里带空格的只有 vcvars；用 call 让它把环境留给后面的 cl
    subprocess.run(f'cmd /s /c "call "{VCVARS}" >nul && cl @"{response}""', check=True, cwd=work)
    env = dict(os.environ, PATH=os.pathsep.join([os.path.join(QT, "bin"), os.path.join(libs, "lib", "x64"), os.environ.get("PATH", "")]))
    return subprocess.run([os.path.join(work, "pacer_smoke.exe"), *sys.argv[1:]], env=env).returncode


if __name__ == "__main__":
    sys.exit(main())
