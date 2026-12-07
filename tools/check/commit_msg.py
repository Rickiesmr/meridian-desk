"""提交信息检查（docs/standards/git-release.md 11）：`类型(模块): 做了什么`。

用作 git commit-msg 钩子：python tools/check/commit_msg.py <提交信息文件>。
类型限 feat、fix、docs、test、refactor、build、upstream、chore；合并和回滚提交放行。
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

TYPES = "feat|fix|docs|test|refactor|build|upstream|chore"
SUBJECT = re.compile(rf"^({TYPES})(\([\w\-/一-龥]+\))?: \S.{{0,99}}$")


def check_message(msg: str) -> list[str]:
    lines = [l for l in msg.splitlines() if not l.startswith("#")]
    subject = lines[0].strip() if lines else ""
    if subject.startswith(("Merge ", "Revert ")):
        return []
    if not SUBJECT.match(subject):
        return [f"提交标题不合格：{subject!r}；格式 `类型(模块): 做了什么`，类型用 {TYPES.replace('|', '、')}"]
    if len(lines) > 1 and lines[1].strip():
        return ["标题和正文之间要空一行"]
    return []


def main(argv: list[str]) -> int:
    if not argv:
        print("用法：commit_msg.py <提交信息文件>")
        return 2
    problems = check_message(Path(argv[0]).read_text(encoding="utf-8"))
    for p in problems:
        print(p)
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
