"""界面令牌检查（docs/standards/ui-design.md 04）：QML 只用 Theme.* 令牌。

src/ui/ 下的 QML（Theme.qml 本身除外，它由 tools/gen_theme.py 从 tokens.json 生成）不写：
颜色字面量（#RRGGBB、rgba()、Qt.rgba()）、写死的动效时长（duration: 300）、写死的尺寸（width: 120 这类）。
0、1 和百分比、布局锚点不算尺寸。
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from _common import iter_files, rel, run  # noqa: E402

COLOR = re.compile(r'"#[0-9A-Fa-f]{3,8}"|\bQt\.rgba\(|\brgba?\(')
DURATION = re.compile(r"\bduration\s*:\s*\d+")
SIZE = re.compile(
    r"\b(width|height|implicitWidth|implicitHeight|spacing|radius|padding|\w*Margin|margins|font\.pixelSize|font\.pointSize)"
    r"\s*:\s*([2-9]|\d{2,})\b"
)


def check(root: Path) -> list[str]:
    out = []
    for p in iter_files(root, "src/ui", (".qml",)):
        if p.name == "Theme.qml":
            continue
        for i, line in enumerate(p.read_text(encoding="utf-8", errors="replace").splitlines()):
            code = line.split("//")[0]
            for pat, msg in ((COLOR, "写死了颜色"), (DURATION, "写死了动效时长"), (SIZE, "写死了尺寸")):
                if pat.search(code):
                    out.append(f"{rel(root, p)}:{i + 1} {msg}，改用 Theme.*")
    return out


if __name__ == "__main__":
    sys.exit(run(check))
