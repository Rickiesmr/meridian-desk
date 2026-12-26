"""把一个 C++ 测试编出来、和已经编好的主界面目标文件（build/mlq/app，tools/build/moonlight.cmd 的产物）链接。

主界面的类牵着整个 moonlight，单独编不出来；这样只编测试这一个文件，测的就是要发布的那份代码。改了 src/app 要先重编主界面。
session_scale_test.py、filestore_test.py、files_e2e.py、streamwindow_test.py 用。
"""
from __future__ import annotations

import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VCVARS = r"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"  # 同 tools/build/moonlight.cmd
QT = Path(os.environ.get("QTDIR", r"C:\Qt\6.11.3\msvc2022_64"))


def make_vars(makefile: Path) -> dict[str, str]:
    """qmake 生成的 Makefile 里的变量：编译参数、头文件目录、库都照主界面的来。"""
    text = re.sub(r"\\\r?\n\s*", " ", makefile.read_text(encoding="utf-8", errors="replace"))
    return dict(re.findall(r"^(\w+)\s*=\s*(.*?)\s*$", text, re.M))


def compile_test(source: Path, out: Path, build: Path = ROOT / "build/mlq/app") -> Path:
    """编译 source，产物放进 out，返回 test.exe。编不过抛 CalledProcessError。"""
    build = build.resolve()
    v = make_vars(build / "Makefile.Release")
    objects = [o for o in v["OBJECTS"].split() if Path(o).name != "main.obj"]
    libs = v["LIBS"].replace(str(QT / "lib/Qt6EntryPoint.lib"), "")  # 测试有自己的 main，是控制台程序
    # 参数太长，命令行放不下，走响应文件；/Fd 指到临时目录，不碰主界面的 pdb
    flags = re.sub(r"/Fd\S+|\$\(DEFINES\)|-Zi", "", v["CXXFLAGS"])
    (out / "cl.rsp").write_text(f'{flags} {v["DEFINES"]} {v["INCPATH"]} -c "{source}" "/Fo{out / "test.obj"}"', encoding="utf-8")
    (out / "link.rsp").write_text(f'/NOLOGO /SUBSYSTEM:CONSOLE "/OUT:{out / "test.exe"}" "{out / "test.obj"}" '
                                  + " ".join(objects) + " " + libs, encoding="utf-8")
    cmd = out / "build.cmd"
    cmd.write_text(f'@call "{VCVARS}" >nul || exit /b 1\n@cl @"{out / "cl.rsp"}" || exit /b 2\n@link @"{out / "link.rsp"}" || exit /b 3\n',
                   encoding="utf-8")
    subprocess.run(["cmd", "/c", str(cmd)], cwd=build, check=True)
    return out / "test.exe"


def environment() -> dict[str, str]:
    """测试程序和主界面要用的 DLL 都在 PATH 里。"""
    deps = [QT / "bin", ROOT / "upstream/moonlight-qt/libs/windows/lib/x64", ROOT / "build/mlq/AntiHooking/release"]
    return dict(os.environ, PATH=os.pathsep.join(map(str, deps)) + os.pathsep + os.environ["PATH"])


def run_test(source: Path, build: Path = ROOT / "build/mlq/app", timeout: int = 60) -> int:
    """编译并运行，返回测试的退出码。"""
    with tempfile.TemporaryDirectory() as tmp:
        return subprocess.run([str(compile_test(source, Path(tmp), build))], env=environment(), timeout=timeout).returncode
