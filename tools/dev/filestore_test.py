"""T-R047-2（文件传输窗口动磁盘的规则）：编译并运行 filestore_test.cpp。退出码就是测试的。

用法：python tools/dev/filestore_test.py [主界面的构建目录，默认 build/mlq/app]。改了 src/app 要先重编主界面
"""
import sys
from pathlib import Path

from app_objects import ROOT, run_test

if __name__ == "__main__":
    build = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "build/mlq/app"
    sys.exit(run_test(ROOT / "tools/dev/filestore_test.cpp", build))
