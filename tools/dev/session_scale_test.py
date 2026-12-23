"""T-R044-1（控制端视图模型）：编译并运行 session_scale_test.cpp。

SessionModel 牵着整个 moonlight，单独编不出来，所以借已经编好的主界面（tools/build/moonlight.cmd 的产物 build/mlq/app）：
只编测试这一个文件，和主界面除 main 以外的目标文件链接。改了 src/app 要先重编主界面再跑。退出码就是测试的。

用法：python tools/dev/session_scale_test.py [主界面的构建目录，默认 build/mlq/app]
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
VCVARS = r"C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"  # 同 tools/build/moonlight.cmd
QT = Path(os.environ.get("QTDIR", r"C:\Qt\6.11.3\msvc2022_64"))


def make_vars(makefile: Path) -> dict[str, str]:
    """qmake 生成的 Makefile 里的变量：编译参数、头文件目录、库都照主界面的来。"""
    text = re.sub(r"\\\r?\n\s*", " ", makefile.read_text(encoding="utf-8", errors="replace"))
    return dict(re.findall(r"^(\w+)\s*=\s*(.*?)\s*$", text, re.M))


def main() -> int:
    build = Path(sys.argv[1] if len(sys.argv) > 1 else ROOT / "build/mlq/app").resolve()
    v = make_vars(build / "Makefile.Release")
    objects = [o for o in v["OBJECTS"].split() if Path(o).name != "main.obj"]
    libs = v["LIBS"].replace(str(QT / "lib/Qt6EntryPoint.lib"), "")  # 测试有自己的 main，是控制台程序
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        # 参数太长，命令行放不下，走响应文件；/Fd 指到临时目录，不碰主界面的 pdb
        flags = re.sub(r"/Fd\S+|\$\(DEFINES\)|-Zi", "", v["CXXFLAGS"])
        (out / "cl.rsp").write_text(f'{flags} {v["DEFINES"]} {v["INCPATH"]} -c "{ROOT / "tools/dev/session_scale_test.cpp"}" '
                                    f'"/Fo{out / "test.obj"}"', encoding="utf-8")
        (out / "link.rsp").write_text(f'/NOLOGO /SUBSYSTEM:CONSOLE "/OUT:{out / "test.exe"}" "{out / "test.obj"}" '
                                      + " ".join(objects) + " " + libs, encoding="utf-8")
        cmd = out / "build.cmd"
        cmd.write_text(f'@call "{VCVARS}" >nul || exit /b 1\n@cl @"{out / "cl.rsp"}" || exit /b 2\n@link @"{out / "link.rsp"}" || exit /b 3\n',
                       encoding="utf-8")
        built = subprocess.run(["cmd", "/c", str(cmd)], cwd=build)
        if built.returncode:
            return built.returncode
        deps = [QT / "bin", ROOT / "upstream/moonlight-qt/libs/windows/lib/x64", ROOT / "build/mlq/AntiHooking/release"]
        env = dict(os.environ, PATH=os.pathsep.join(map(str, deps)) + os.pathsep + os.environ["PATH"])
        return subprocess.run([str(out / "test.exe")], env=env, timeout=60).returncode


if __name__ == "__main__":
    sys.exit(main())
