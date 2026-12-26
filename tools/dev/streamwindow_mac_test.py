"""T-R046-1 的 Mac 版：编译并运行 streamwindow_mac_test.mm。退出码就是测试的。要在 Mac 上跑，而且有人登录着桌面。

用法：python3 tools/dev/streamwindow_mac_test.py [主界面的构建目录，默认 build/mac/mlq/app]。改了 src/app 要先重编主界面
"""
import sys
from pathlib import Path

from app_objects import BUILD, ROOT, run_test

if __name__ == "__main__":
    sys.exit(run_test(ROOT / "tools/dev/streamwindow_mac_test.mm", Path(sys.argv[1]) if len(sys.argv) > 1 else BUILD))
