"""Mac 真的系统剪贴板（R-007，bugfix.md 2026-12-29）：编译并运行 clipboard_mac_test.mm，约 30 秒，只能在 Mac 上跑。退出码就是测试的，77 是有人在用、没测。

用法：python tools/dev/clipboard_mac_test.py [主界面的构建目录，默认是本机平台的那个]。改了 src/app 要先重编主界面
"""
import sys
from pathlib import Path

from app_objects import BUILD, ROOT, run_test

if __name__ == "__main__":
    sys.exit(run_test(ROOT / "tools/dev/clipboard_mac_test.mm", Path(sys.argv[1]) if len(sys.argv) > 1 else BUILD))
