"""剪贴板双向同步（R-007，bugfix.md 2026-12-29）：编译并运行 clipboard_test.cpp，约 40 秒。退出码就是测试的。

用法：python tools/dev/clipboard_test.py [主界面的构建目录，默认是本机平台的那个]。改了 src/app 要先重编主界面
"""
import sys
from pathlib import Path

from app_objects import BUILD, ROOT, run_test

if __name__ == "__main__":
    sys.exit(run_test(ROOT / "tools/dev/clipboard_test.cpp", Path(sys.argv[1]) if len(sys.argv) > 1 else BUILD))
