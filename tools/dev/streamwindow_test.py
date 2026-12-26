"""T-R046-1：编译 streamwindow_test.cpp，在看不见的桌面上跑（屏幕上不出现任何东西），打印结果。退出码就是测试的。

用法：python tools/dev/streamwindow_test.py。改了 src/app 要先重编主界面（tools/build/moonlight.cmd）
"""
import ctypes as C
import sys
import tempfile
import uuid
from ctypes import wintypes as W
from pathlib import Path

from app_objects import ROOT, compile_test, environment
from tray_quit_smoke import k, launch, u


def main() -> int:
    with tempfile.TemporaryDirectory() as tmp:
        d = Path(tmp)
        exe, log = compile_test(ROOT / "tools/dev/streamwindow_test.cpp", d), d / "out.txt"
        name = "md-title-" + uuid.uuid4().hex[:8]
        desk = u.CreateDesktopW(name, None, None, 0, 0x10000000, None)
        pi = launch(exe, name, environment(), f' "{log}"')
        done = k.WaitForSingleObject(pi.process, 60000) == 0
        code = W.DWORD()
        k.GetExitCodeProcess(W.HANDLE(pi.process), C.byref(code))
        if not done:
            k.TerminateProcess(pi.process, 1)
            k.WaitForSingleObject(pi.process, 5000)
        u.CloseDesktop(desk)
        print(log.read_text(encoding="utf-8") if log.exists() else "没有输出")
        print("退出码", hex(code.value) if done else "超时，已结束")
        return code.value if done else 1


if __name__ == "__main__":
    sys.exit(main())
