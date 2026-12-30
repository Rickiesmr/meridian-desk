"""首次向导「允许被控」、连接码小窗、默认码率的界面测试（bugfix.md 2026-12-30）：跑 tst_wizard.qml，不出现窗口。

做法和 control_center_ui_test.py 一样，多一步：界面用到的 C++ 视图模型换成 FAKES 里的替身。
用法：python tools/dev/wizard_ui_test.py [--shots 存截图的文件夹] [qmltestrunner 的其他参数]
"""
from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from control_center_ui_test import MAC, QT, ROOT, assemble, environment

# 替身只有这几页用到的属性；did 记下界面让它做了什么。名字和 C++ 里的一致，少了哪个 QML 会直接报错
FAKES = {
    "Fakes.qml": """pragma Singleton
import QtQuick
QtObject {
    /// 最近建的那个 HostModel、WizardModel
    property var host
    property var wizard
}
""",
    "HostModel.qml": """import QtQuick
QtObject {
    id: m
    property bool active
    property bool loaded: true
    property bool allowControl: false
    property bool permissionsOk: false
    property string hostProblem
    property string error
    property var permissions: [{ name: "防火墙", granted: false }]
    property var did: []
    signal changed()
    function setAllowControl(on) { did = did.concat([on]); allowControl = on; changed() }
    function grant(name) {}
    Component.onCompleted: Fakes.host = m
}
""",
    "WizardModel.qml": """import QtQuick
QtObject {
    id: m
    enum LoginState { Idle, Waiting, Failed, Ok }
    property int loginState: 0
    property bool officialClientRunning: false
    property bool browserFailed: false
    property string loginError
    property string loginUrl
    property real loginDeadline: 0
    property string displayName: "alice"
    property string address: "100.64.0.1"
    function login() {}
    Component.onCompleted: Fakes.wizard = m
}
""",
    "ClipboardWatch.qml": "import QtQuick\nQtObject { function copy(t) {} }\n",
    # 是不是“定过”的规则在 C++ 里（sessionmodel.cpp），由 devices_test.cpp 测；这里只照着做
    "SessionModel.qml": """pragma Singleton
import QtQuick
QtObject {
    property bool matchDisplay: true
    property bool chosen: false
    readonly property bool autoBitrate: matchDisplay && !chosen
    property var defaultQuality: ({ width: 1920, height: 1080, fps: 60, bitrateKbps: 20000 })
    function setDefaultQuality(w, h, f, b) {
        if (b !== defaultQuality.bitrateKbps) chosen = true
        defaultQuality = { width: w, height: h, fps: f, bitrateKbps: b }
    }
    function resetBitrate() { setDefaultQuality(defaultQuality.width, defaultQuality.height, defaultQuality.fps, 20000); chosen = false }
}
""",
}


def main() -> int:
    args, shots = sys.argv[1:], None
    if args[:1] == ["--shots"]:
        shots, args = Path(args[1]).resolve(), args[2:]
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        assemble(work)
        for module in ("pages", "host", "wizard"):
            shutil.copytree(ROOT / "src/ui" / module, work / module)
        app = work / "meridiandesk/app"
        app.mkdir(parents=True)
        lines = ["module meridiandesk.app"]
        for name, text in FAKES.items():
            (app / name).write_text(text, encoding="utf-8")
            lines.append(("singleton " if text.startswith("pragma Singleton") else "") + f"{name[:-4]} 1.0 {name}")
        (app / "qmldir").write_text("\n".join(lines) + "\n", encoding="utf-8")
        test = work / "tst_wizard.qml"
        shutil.copy(ROOT / "tools/dev/tst_wizard.qml", test)
        code = subprocess.run([str(QT / "bin" / ("qmltestrunner" if MAC else "qmltestrunner.exe")), "-import", str(work), "-input", str(test), *args],
                              cwd=work, env=environment(work), timeout=180).returncode
        if shots:
            shots.mkdir(parents=True, exist_ok=True)
            for png in work.glob("*.png"):
                shutil.copy(png, shots)
        return code


if __name__ == "__main__":
    sys.exit(main())
