"""一条命令跑全部测试和检查（docs/standards/testing.md 03）：python tools/test.py

依次：检查脚本的违规演示 → 全部检查 → 协议契约（buf lint、格式、生成代码是否最新、兼容）→ Go 格式、vet（含验收测试构建）、发布构建不含假组网、单元测试（src/svc）→ 验收测试（tests/acceptance）。
验收测试默认允许“待实现”；加 --strict 时待实现也算失败。
C++（src/host）和 QML（src/ui）的测试在对应组件有代码后加进 STEPS。
任何一步失败就以非零退出，devflow 的 test_cmd 和 CI 都用它。
"""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def go() -> str:
    """找 go：PATH 里没有时用 Windows 默认安装位置（新装后当前终端的 PATH 可能还没刷新）。"""
    found = shutil.which("go")
    if found:
        return found
    default = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "Go/bin/go.exe"
    if default.exists():
        return str(default)
    sys.exit("找不到 go，先安装 Go（见 PROJECT_SNAPSHOT.md 第 2 节）")


STEPS = [
    ("检查脚本违规演示", [sys.executable, "tools/check/test_checks.py"], ROOT),
    ("全部检查", [sys.executable, "tools/check/all.py"], ROOT),
    ("协议契约", [sys.executable, "tools/proto.py"], ROOT),
    ("界面令牌已生成", [sys.executable, "tools/gen_theme.py", "--check"], ROOT),
    ("Go 格式", None, ROOT / "src/svc"),  # gofmt -l 有输出就算失败，单独处理
    ("Go vet", [go(), "vet", "./..."], ROOT / "src/svc"),
    ("Go vet（验收测试构建）", [go(), "vet", "-tags", "fakenet", "./..."], ROOT / "src/svc"),
    ("发布构建不含假组网", [sys.executable, "tools/check/no_fakenet.py"], ROOT),
    ("Go 单元测试", [go(), "test", "./..."], ROOT / "src/svc"),
    ("验收测试", [sys.executable, "tests/acceptance/run.py"], ROOT),
]


def main() -> int:
    # --strict：验收测试里“待实现”也算失败（第 5 步实现完成的标准，见 tests/acceptance/run.py）
    if "--strict" in sys.argv[1:]:
        STEPS[-1][1].append("--strict")
    env = dict(os.environ, PYTHONIOENCODING="utf-8")
    failed = []
    for name, cmd, cwd in STEPS:
        print(f"== {name}", flush=True)
        if cmd is None:
            gofmt = str(Path(go()).with_name("gofmt" + Path(go()).suffix))
            out = subprocess.run([gofmt, "-l", "."], cwd=cwd, capture_output=True, text=True).stdout.strip()
            ok = not out
            if out:
                print("这些文件没 gofmt：\n" + out)
        else:
            ok = subprocess.run(cmd, cwd=cwd, env=env).returncode == 0
        if not ok:
            failed.append(name)
    print("\n全部通过" if not failed else f"\n失败：{'、'.join(failed)}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
