"""串流窗口换到后面、回到前面（specs/006，moonlight 补丁 stream-tabs）：编译 streamtabs_test.cpp，在看不见的桌面上跑，约 20 秒。只在 Windows 上能跑。

用法：python tools/dev/streamtabs_test.py。改了 moonlight 分叉或 src/app 要先重编主界面。退出码 0 = 全过
"""
import os
import sys
import tempfile
import uuid
from pathlib import Path

from app_objects import ROOT, compile_test, environment
from tray_quit_smoke import k, launch, u

COMMON = ROOT / "upstream/moonlight-qt/moonlight-common-c/moonlight-common-c"


def main() -> int:
    os.environ["CL"] = f'/I"{COMMON / "enet/include"}" ' + os.environ.get("CL", "")
    desktop = "md-st-" + uuid.uuid4().hex[:8]
    desk = u.CreateDesktopW(desktop, None, None, 0, 0x10000000, None)
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        exe, log = compile_test(ROOT / "tools/dev/streamtabs_test.cpp", Path(tmp)), Path(tmp) / "out.txt"
        app = launch(exe, desktop, dict(environment(), TEMP=tmp, TMP=tmp), f' "{log}"')
        if k.WaitForSingleObject(app.process, 90000):
            k.TerminateProcess(app.process, 1)
            k.WaitForSingleObject(app.process, 5000)
        text = log.read_text(encoding="utf-8") if log.exists() else "没跑起来"
    u.CloseDesktop(desk)
    print(text)
    return 0 if "PASS 0" in text else 1


if __name__ == "__main__":
    sys.exit(main())
