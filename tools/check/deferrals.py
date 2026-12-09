"""推迟的事要有主人（design.md 评审记录「主界面和原型差很多的复盘」，K-13 起）。

代码注释里写“X 随 K-xx 做”时，specs/*/design.md 任务清单里 K-xx 那一行必须提到 X：
不然这件事只活在注释里，到了 K-xx 没人记得（窗口材质、检查器渲染图、延迟曲线就是这样漏掉的）。

判法：找“随 K-xx（、K-yy）”，往前取这件事的说法（成对的括号说明先去掉，再取到最近的逗号、句号、冒号或左括号为止），
按“、”“和”、空格、斜杠切成几个词，至少有一个（两个字以上）出现在所提任务的那一行里。
写注释时用任务清单里的叫法；任务清单没写的，先补进任务行再推迟。
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from _common import iter_files, rel, run  # noqa: E402

DEFER = re.compile(r"随\s*(K-\d+(?:\s*[、和]\s*K-\d+)*)")
TASK_ROW = re.compile(r"^\|\s*(K-\d+)\s*\|(.*)$", re.M)
STOPS = "，。；：（(\n"
SUFFIXES = (".qml", ".js", ".cpp", ".h", ".go", ".py", ".mm")


def task_rows(root: Path) -> dict[str, str]:
    """各需求 design.md 任务清单里每个 K 编号那一行的全文。"""
    rows: dict[str, str] = {}
    for design in sorted((root / "specs").glob("*/design.md")):
        for m in TASK_ROW.finditer(design.read_text(encoding="utf-8")):
            rows[m.group(1)] = rows.get(m.group(1), "") + m.group(2)
    return rows


def subject(before: str) -> str:
    """“随 K-xx”前面说的是哪件事：先去掉成对的括号说明，再取到最近的分隔符为止。"""
    s = before
    while True:
        t = re.sub(r"（[^（）]*）|\([^()]*\)", "", s)
        if t == s:
            break
        s = t
    cut = max(s.rfind(c) for c in STOPS)
    s = s[cut + 1:]
    return re.sub(r"^\s*(//+|#+|\*+)\s*", "", s).strip()


def words(text: str) -> list[str]:
    return [w for w in re.split(r"[、和\s/“”「」]+", text) if len(w) >= 2]


def check(root: Path) -> list[str]:
    rows = task_rows(root)
    problems = []
    for p in iter_files(root, "src", SUFFIXES):
        if ".pb." in p.name or p.name.endswith("_pb2.py"):
            continue
        for n, line in enumerate(p.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
            for m in DEFER.finditer(line):
                ids = re.findall(r"K-\d+", m.group(1))
                what = subject(line[:m.start()])
                missing = [k for k in ids if k not in rows]
                if missing:
                    problems.append(f"{rel(root, p)}:{n} 推迟到 {'、'.join(missing)}，但任务清单里没有这一片")
                    continue
                if not any(w in rows[k] for k in ids for w in words(what)):
                    problems.append(f"{rel(root, p)}:{n} “{what}”推迟到 {'、'.join(ids)}，"
                                    f"但任务清单那一行没提到它（先写进任务行，或改用任务行里的叫法）")
    return problems


if __name__ == "__main__":
    sys.exit(run(check))
