"""检查：发布构建的组网服务不含假组网（design.md「验收驱动层架构」）。

假组网（src/svc/net/fakenet）由测试服务器给出 WhoIs 和对端地址，进了产品就是冒充身份的后门，
所以它只能在 build tag fakenet 下编译。这里列出不带 tag 时 meridiandesk-svc 的全部依赖，出现 fakenet 就失败。
"""
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
go = shutil.which("go") or str(Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "Go/bin/go.exe")
deps = subprocess.run([go, "list", "-deps", "./cmd/meridiandesk-svc"], cwd=ROOT / "src/svc",
                      capture_output=True, text=True, check=True).stdout.split()
bad = [d for d in deps if "fakenet" in d]
if bad:
    sys.exit("发布构建的 meridiandesk-svc 依赖了假组网：" + "、".join(bad))
print("no_fakenet: 通过")
