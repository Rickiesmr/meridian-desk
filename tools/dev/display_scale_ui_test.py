"""T-R044-1（界面部分）、R-045 画质面板那一行：串流工具条的「显示缩放」。

用 Qt 自带的 qmltestrunner 跑 tst_display_scale.qml：真的 src/ui/session、src/ui/base，在内存里画（offscreen），
不出现窗口、不动系统的鼠标键盘。只在本机有 Qt 时能跑。退出码就是 qmltestrunner 的。

用法：python tools/dev/display_scale_ui_test.py [qmltestrunner 的其他参数]
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
QT = Path(os.environ.get("QTDIR", r"C:/Qt/6.11.3/msvc2022_64"))


def assemble(work: Path) -> None:
    """把界面源文件摆成 QML 能 import 的样子：主题在程序里是用 C++ 登记的单例，这里给它一个 qmldir。"""
    theme = work / "meridiandesk/theme"
    theme.mkdir(parents=True)
    shutil.copy(ROOT / "src/ui/Theme.qml", theme)
    (theme / "qmldir").write_text("module meridiandesk.theme\nsingleton Theme 1.0 Theme.qml\n", encoding="utf-8")
    for module in ("base", "session"):
        shutil.copytree(ROOT / "src/ui" / module, work / module)
    fonts = work / "fonts"  # offscreen 不读系统字体，没有字体时文字宽度全是假的，“有没有被切掉”就白测了
    fonts.mkdir()
    # Theme.fontFamily 在 Win 上是微软雅黑 UI；offscreen 只认 .ttf 后缀，改名就读得进（实测）
    for f in ("msyh.ttc", "msyhbd.ttc"):
        shutil.copy(Path(os.environ["WINDIR"], "Fonts", f), fonts / Path(f).with_suffix(".ttf"))


def environment(work: Path) -> dict[str, str]:
    """在内存里画、用界面真正的字体和控件样式（moonlight 的 main.cpp 设的是 Material）。"""
    return dict(os.environ, QT_QPA_PLATFORM="offscreen", QT_QPA_FONTDIR=str(work / "fonts"), QT_QUICK_BACKEND="software",
                QT_QUICK_CONTROLS_STYLE="Material", QT_FORCE_STDERR_LOGGING="1")


def main() -> int:
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        assemble(work)
        test = work / "tst_display_scale.qml"
        shutil.copy(ROOT / "tools/dev/tst_display_scale.qml", test)
        return subprocess.run([str(QT / "bin/qmltestrunner.exe"), "-import", str(work), "-input", str(test), *sys.argv[1:]],
                              cwd=work, env=environment(work), timeout=120).returncode


if __name__ == "__main__":
    sys.exit(main())
