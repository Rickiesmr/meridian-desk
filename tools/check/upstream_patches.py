"""上游补丁检查（docs/standards/upstream.md 02）。

对每个 upstream/<名字> 子模块，找出“上游固定版本之后我们加的提交”，要求：
- 提交标题以 `onedesk:` 开头；
- 每个提交的短哈希或标题登记在 upstream/PATCHES.md；
- 改动里新增的代码行附近有 `onedesk:` 注释（提交 diff 里至少出现一次）。
上游固定版本记在 upstream/PATCHES.md 的「基线」表（名字 | 标签）。还没有补丁时检查直接通过。
"""
from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from _common import run  # noqa: E402

BASE_ROW = re.compile(r"^\|\s*(\w[\w\-]*)\s*\|\s*`?([^`|\s]+)`?\s*\|", re.M)


def git(cwd: Path, *args: str) -> str:
    return subprocess.run(["git", "-c", "i18n.logOutputEncoding=utf-8", *args], cwd=cwd, capture_output=True,
                          text=True, encoding="utf-8", errors="replace").stdout or ""


def check(root: Path) -> list[str]:
    patches = root / "upstream/PATCHES.md"
    if not (root / "upstream").exists():
        return []
    if not patches.exists():
        return ["upstream/PATCHES.md 不存在"]
    text = patches.read_text(encoding="utf-8")
    out = []
    for name, tag in BASE_ROW.findall(text):
        mod = root / "upstream" / name
        if not (mod / ".git").exists():
            continue
        log = git(mod, "log", "--format=%h%x09%s", f"{tag}..HEAD")
        for line in filter(None, log.splitlines()):
            sha, subject = line.split("\t", 1)
            if not subject.startswith("onedesk:"):
                out.append(f"upstream/{name} {sha} 提交标题要以 onedesk: 开头：{subject}")
            if sha not in text and subject not in text:
                out.append(f"upstream/{name} {sha} 没登记在 upstream/PATCHES.md")
            # --format= 已去掉提交信息，这里只看新增的代码行（不含 +++ 文件头）
            diff = git(mod, "show", "--format=", "-U0", sha)
            added = [l for l in diff.splitlines() if l.startswith("+") and not l.startswith("+++")]
            if not any("onedesk:" in l for l in added):
                out.append(f"upstream/{name} {sha} 改动处缺少 onedesk: 注释")
    return out


if __name__ == "__main__":
    sys.exit(run(check))
