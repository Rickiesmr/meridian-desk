"""串流工具条面板什么时候收起的检查。

规则（用户）：画质面板点别处就收；文件传输面板只有点「收起」、再点工具条按钮或按 Esc 才收，点远程画面、
去别的程序复制文件、鼠标移开都不收（2026-12-14 晚，Mac 控制 Mac 试 0.1.47 后定的）。
用 Qt 自带的 qml 运行器打开真的 StreamToolbar（src/ui/session），文件传输面板接假数据，每个面板跑两种情况：
  1. 激活被拒：把小窗的 requestActivate 换成空函数（Windows 拖放后、别的程序占着前台时就是这样），鼠标不在工具条上；
  2. 正常：展开后另一个顶层窗口拿到激活（相当于点了串流画面或别的窗口）。
画质面板两种都要收起，文件传输面板两种都要还开着。不模拟鼠标键盘，只在本进程里切窗口激活。全过时打印 PASS、退出码 0。

用法：python tools/dev/toolbar_away_repro.py [qml.exe 路径]
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
QML = sys.argv[1] if len(sys.argv) > 1 else r"C:/Qt/6.11.3/msvc2022_64/bin/qml.exe"

HARNESS = """import QtQuick
import QtQuick.Window
import "session"
StreamToolbar {
    id: tb
    visible: true
    deviceName: "Test"; linkKind: "direct"; latencyMs: 11; windowed: true
    shelf: QtObject {
        property var files: []; property var peerFiles: []; property var received: []; property string message: ""
        function add(u) {} function paste() { return false } function remove(id) {} function fetch(id) {}
    }
    %(override)s
    Window { id: other; transientParent: null; width: 200; height: 120; visible: false; title: "other" }
    Timer { interval: 1000; running: true; onTriggered: tb.panel = "%(panel)s" }
    Timer { interval: 2500; running: %(switch)s; onTriggered: { other.visible = true; other.requestActivate() } }
    Timer { interval: 5000; running: true; onTriggered: { console.log("RESULT panel=" + JSON.stringify(tb.panel)); Qt.quit() } }
}
"""


def run(work: Path, panel: str, refused: bool) -> str:
    main = work / "main.qml"
    main.write_text(HARNESS % {
        "panel": panel,
        "override": 'function requestActivate() {}' if refused else "",
        "switch": "false" if refused else "true",
    }, encoding="utf-8")
    env = dict(os.environ, QT_FORCE_STDERR_LOGGING="1")
    out = subprocess.run([QML, "-I", str(work), str(main)], cwd=work, env=env, stdout=subprocess.PIPE,
                         stderr=subprocess.STDOUT, timeout=60).stdout.decode("utf-8", "replace")
    line = next((l for l in out.splitlines() if "RESULT" in l), "RESULT (none)")
    return line.split("RESULT", 1)[1].strip()


def main() -> int:
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        (work / "meridiandesk" / "theme").mkdir(parents=True)
        shutil.copy(ROOT / "src/ui/Theme.qml", work / "meridiandesk/theme/Theme.qml")
        (work / "meridiandesk/theme/qmldir").write_text("module meridiandesk.theme\nsingleton Theme 1.0 Theme.qml\n")
        shutil.copytree(ROOT / "src/ui/base", work / "base")
        shutil.copytree(ROOT / "src/ui/session", work / "session")
        ok = True
        for panel, want, label in (("quality", "", "收起"), ("files", "files", "还开着")):
            for name, refused in (("激活被拒、鼠标不在上面", True), ("点到别的窗口", False)):
                got = run(work, panel, refused)
                good = got == f'panel="{want}"'
                ok &= good
                print(f"{'通过' if good else '没过'}：{panel} 面板，{name}：5 秒时 {got}（要{label}）")
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
