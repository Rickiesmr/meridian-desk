"""检查脚本共用的小工具：找仓库根、遍历源文件、统一的违规输出格式。

每个检查脚本导出 check(root) -> list[str]，返回违规描述（“路径:行号 说明”）；
单独运行时打印违规并以非零退出码结束，供提交前检查和 CI 使用（docs/standards/）。
"""
from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# 上游源码和生成物不归我们的规范管；对上游的改动由 upstream_patches.py 单独检查。
SKIP_DIRS = {"upstream", "build", "out", ".git", "node_modules", "site", "vendor"}


def iter_files(root: Path, base: str, suffixes: tuple[str, ...]):
    """遍历 root/base 下指定后缀的文件，跳过上游和构建目录。"""
    start = root / base
    if not start.exists():
        return
    for p in sorted(start.rglob("*")):
        if p.is_file() and p.suffix in suffixes and not (SKIP_DIRS & set(p.relative_to(root).parts)):
            yield p


def rel(root: Path, p: Path) -> str:
    return p.relative_to(root).as_posix()


def run(check, argv=None) -> int:
    """命令行入口：可传一个目录作为仓库根（违规演示用临时目录）。"""
    argv = sys.argv[1:] if argv is None else argv
    root = Path(argv[0]).resolve() if argv else ROOT
    problems = check(root)
    for p in problems:
        print(p)
    name = Path(sys.modules[check.__module__].__file__).stem
    print(f"{name}: {'通过' if not problems else f'{len(problems)} 处违规'}")
    return 1 if problems else 0
