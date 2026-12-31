"""T-R046-2、T-R047-4、T-R044-1（界面部分）、R-045 画质面板那一行：控制中心、标题栏按钮、全屏工具条、文件传输窗口。

标签条（specs/006 T-R602-2）在 tst_session_tabs.qml，一起跑。
用 Qt 自带的 qmltestrunner 跑：真的 src/ui/session、src/ui/base，在内存里画（offscreen），
不出现窗口、不动系统的鼠标键盘。只在本机有 Qt 时能跑。退出码就是 qmltestrunner 的。

用法：python tools/dev/control_center_ui_test.py [--shots 存截图的文件夹] [qmltestrunner 的其他参数]
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
MAC = sys.platform == "darwin"  # Mac 上要用 QTDIR 指出 Qt 在哪（tools/build/mac_deps.sh 装的那份）
QT = Path(os.environ.get("QTDIR", r"C:/Qt/6.11.3/msvc2022_64"))


def assemble(work: Path) -> None:
    """把界面源文件摆成 QML 能 import 的样子：主题在程序里是用 C++ 登记的单例，这里给它一个 qmldir。"""
    theme = work / "meridiandesk/theme"
    theme.mkdir(parents=True)
    shutil.copy(ROOT / "src/ui/Theme.qml", theme)
    (theme / "qmldir").write_text("module meridiandesk.theme\nsingleton Theme 1.0 Theme.qml\n", encoding="utf-8")
    for module in ("base", "session", "devices", "art"):
        shutil.copytree(ROOT / "src/ui" / module, work / module)
    fonts = work / "fonts"  # offscreen 不读系统字体，没有字体时文字宽度全是假的，“有没有被切掉”就白测了
    fonts.mkdir()
    if MAC:  # offscreen 在 Mac 上读的就是系统字体
        return
    # Theme.fontFamily 在 Win 上是微软雅黑 UI；offscreen 只认 .ttf 后缀，改名就读得进（实测）
    for f in ("msyh.ttc", "msyhbd.ttc"):
        shutil.copy(Path(os.environ["WINDIR"], "Fonts", f), fonts / Path(f).with_suffix(".ttf"))


def environment(work: Path) -> dict[str, str]:
    """在内存里画、用界面真正的字体和控件样式（moonlight 的 main.cpp 设的是 Material）。"""
    return dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_QPA_FONTDIR=str(work / "fonts"), QT_QUICK_BACKEND="software",
                QT_QUICK_CONTROLS_STYLE="Material", QT_FORCE_STDERR_LOGGING="1")


def main() -> int:
    args = sys.argv[1:]
    shots = None
    if args[:1] == ["--shots"]:
        shots, args = Path(args[1]).resolve(), args[2:]
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        assemble(work)
        code = 0
        for name in ("tst_control_center.qml", "tst_session_tabs.qml"):
            shutil.copy(ROOT / "tools/dev" / name, work)
            code |= subprocess.run([str(QT / "bin" / ("qmltestrunner" if MAC else "qmltestrunner.exe")), "-import", str(work), "-input", str(work / name), *args],
                                   cwd=work, env=environment(work), timeout=180).returncode
        if shots:
            shots.mkdir(parents=True, exist_ok=True)
            for png in work.glob("*.png"):
                shutil.copy(png, shots)
        return code


if __name__ == "__main__":
    sys.exit(main())
