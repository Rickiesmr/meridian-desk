"""标签页的几块逻辑（specs/006 T-R604-1、T-R605-2）：编译并运行 session_tabs_test.cpp。退出码就是测试的。

用法：python tools/dev/session_tabs_test.py [主界面的构建目录，默认是本机平台的那个]。改了 src/app 要先重编主界面
"""
import sys
from pathlib import Path

from app_objects import BUILD, ROOT, run_test

if __name__ == "__main__":
    sys.exit(run_test(ROOT / "tools/dev/session_tabs_test.cpp", Path(sys.argv[1]) if len(sys.argv) > 1 else BUILD))
