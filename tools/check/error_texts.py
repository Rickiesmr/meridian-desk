"""错误文字检查：主界面的错误码文字表（src/app/ipc/ipcclient.cpp 的 codeText）要和 src/protocol/errors.md「错误码」表逐条一致。

起因（2026-12-11）：主界面那张表是手抄的，errors.md 加了码忘了抄——R-036 的 DIRECT_PIN_WRONG 在主界面上变成“出了点问题”，
排查时又发现 TOO_LARGE、TOO_MANY_FILES 等 5 个老码早就漏了（剪贴板超过 1 MB 的提示一直显示“出了点问题”）。
- errors.md 里每个错误码都要在 codeText 表里；
- 两边的文字要一样（主界面文字以 errors.md 为准，改文字先改那张表；errors.md 的 {} 占位对应 %1）。
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from _common import run  # noqa: E402

MD = "src/protocol/errors.md"
CPP = "src/app/ipc/ipcclient.cpp"
ROW = re.compile(r"^\|\s*`([A-Z0-9_]+)`\s*\|\s*([^|]+?)\s*\|", re.M)
ENTRY = re.compile(r'\{"([A-Z0-9_]+)", QT_TRANSLATE_NOOP\("codes", "([^"]*)"\)\}')


def check(root: Path) -> list[str]:
    md, cpp = root / MD, root / CPP
    if not md.exists() or not cpp.exists():
        return []
    sec = md.read_text(encoding="utf-8").split("## 错误码", 1)
    if len(sec) < 2:
        return [f"{MD} 没有「错误码」一节"]
    # errors.md 里的占位写成 {} 或 {显示名}，主界面写成 Qt 的 %1
    want = {c: re.sub(r"\{[^}]*\}", "%1", t) for c, t in ROW.findall(sec[1].split("\n## ", 1)[0])}
    have = dict(ENTRY.findall(cpp.read_text(encoding="utf-8")))
    out = []
    for code, text in want.items():
        if code not in have:
            out.append(f"{CPP} 的 codeText 缺错误码 {code}（{MD}）：主界面会显示成“出了点问题”")
        elif have[code] != text:
            out.append(f"{CPP} 里 {code} 的文字和 {MD} 不一样：{have[code]!r} ≠ {text!r}")
    return out


if __name__ == "__main__":
    run(check)
