"""注释检查（docs/standards/comments.md 01）。

- src/ 下每个源文件开头几行要有注释，说明这个文件做什么；
- C++ 头文件里公开的类和函数声明前要有 /// 文档注释；
- QML 文件对外的 property 和 signal 前要有注释。
需求编号是否写对靠评审，这里只查“有没有写”。
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from _common import iter_files, rel, run  # noqa: E402

HEAD_LINES = 5
COMMENT_START = {
    ".go": ("//",), ".h": ("//", "/*"), ".cpp": ("//", "/*"), ".mm": ("//", "/*"),
    ".qml": ("//", "/*"), ".py": ('"""', "#"), ".proto": ("//",),
}
# 头文件里需要 /// 的公开声明：class/struct 定义和自由函数声明（粗判，宁可多报由人确认）
CPP_DECL = re.compile(r"^\s*(class|struct)\s+\w+[^;]*$|^\s*[\w:<>,\s\*&]+\s+\w+\s*\([^;]*\)\s*(const)?\s*;\s*$")
QML_PUBLIC = re.compile(r"^\s*(property\s+\w+\s+\w+|signal\s+\w+|required\s+property)")


def head_has_comment(lines: list[str], starts: tuple[str, ...]) -> bool:
    """开头几行里第一行非空、非 shebang 的内容必须是注释。"""
    for line in lines[:HEAD_LINES]:
        s = line.strip()
        if not s or s.startswith("#!"):
            continue
        return s.startswith(starts)
    return False


def preceded_by_comment(lines: list[str], i: int, marks: tuple[str, ...]) -> bool:
    j = i - 1
    while j >= 0 and lines[j].strip().startswith(("template", "[[", "Q_")):
        j -= 1
    return j >= 0 and lines[j].strip().startswith(marks)


def check(root: Path) -> list[str]:
    out = []
    for p in iter_files(root, "src", tuple(COMMENT_START)):
        lines = p.read_text(encoding="utf-8", errors="replace").splitlines()
        if p.name.endswith("_test.go"):
            starts = ("//",)
        else:
            starts = COMMENT_START[p.suffix]
        if not head_has_comment(lines, starts):
            out.append(f"{rel(root, p)}:1 文件开头缺少职责说明注释")
        if p.suffix == ".h":
            for i, line in enumerate(lines):
                if CPP_DECL.match(line) and "private:" not in line and not preceded_by_comment(lines, i, ("///", "*/", "//")):
                    out.append(f"{rel(root, p)}:{i + 1} 公开声明缺少 /// 文档注释")
        if p.suffix == ".qml":
            for i, line in enumerate(lines):
                if QML_PUBLIC.match(line) and not preceded_by_comment(lines, i, ("//", "*/")) and "//" not in line:
                    out.append(f"{rel(root, p)}:{i + 1} 对外 property/signal 缺少注释")
    return out


if __name__ == "__main__":
    sys.exit(run(check))
