"""主程序的标签管理在凑巧的时序下不留没人管的会话（specs/006 R-606、R-608）：编译并运行 sessionhub_test.cpp。退出码就是测试的。

用法：python tools/dev/sessionhub_test.py [主界面的构建目录，默认是本机平台的那个]。改了 src/app 要先重编主界面
"""
import sys
from pathlib import Path

from app_objects import BUILD, ROOT, run_test

if __name__ == "__main__":
    sys.exit(run_test(ROOT / "tools/dev/sessionhub_test.cpp", Path(sys.argv[1]) if len(sys.argv) > 1 else BUILD))
