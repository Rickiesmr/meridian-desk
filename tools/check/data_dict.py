"""数据字典检查（docs/standards/database.md 08）。

- src/svc/config/ 里带 json 标签的字段，都要在 docs/system/data-dictionary.md 登记（以 `字段名` 出现）；
- 字段名小写加下划线；
- CurrentVersion = N 时，1..N-1 每个版本都要有迁移函数（migrations[i] 或 migrateVi 形式）。
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from _common import iter_files, rel, run  # noqa: E402

DICT = "docs/system/data-dictionary.md"
TAG = re.compile(r'json:"([^",]+)')
VERSION = re.compile(r"CurrentVersion\s*=\s*(\d+)")
SNAKE = re.compile(r"^[a-z][a-z0-9_]*$")


def check(root: Path) -> list[str]:
    out = []
    dict_path = root / DICT
    dict_text = dict_path.read_text(encoding="utf-8") if dict_path.exists() else ""
    files = [p for p in iter_files(root, "src/svc/config", (".go",)) if not p.name.endswith("_test.go")]
    if files and not dict_text:
        out.append(f"{DICT} 不存在")
    for p in files:
        text = p.read_text(encoding="utf-8")
        for i, line in enumerate(text.splitlines()):
            for name in TAG.findall(line):
                if name == "-":
                    continue
                if not SNAKE.match(name):
                    out.append(f"{rel(root, p)}:{i + 1} 字段 {name} 要用小写加下划线")
                if dict_text and f"`{name}`" not in dict_text:
                    out.append(f"{rel(root, p)}:{i + 1} 字段 {name} 没在 {DICT} 登记")
        m = VERSION.search(text)
        if m:
            for v in range(1, int(m.group(1))):
                if not re.search(rf"migrations\[{v}\]|^\s*{v}\s*:|migrateV{v}\b", text, re.M):
                    out.append(f"{rel(root, p)} 缺少从 schema_version {v} 升级的迁移函数")
    return out


if __name__ == "__main__":
    sys.exit(run(check))
