"""对比度检查（docs/standards/ui-design.md 04）：tokens.json 里的文字颜色在各自底色上达到 WCAG AA（≥ 4.5:1）。

半透明颜色先叠到底色上再算；底色浅色用卡片白，深色用 tokens 里的 card。
要检查的组合列在 PAIRS 里，加新的文字颜色时同步加一行。
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from _common import run  # noqa: E402

TOKENS = "docs/system/design-system/tokens.json"
# (文字令牌, 底色令牌)；底色 None 表示用该模式的 card
PAIRS = [("text1", None), ("text2", None), ("text3", None), ("green", None), ("orange", None), ("red", None),
         ("onAccent", "accent"), ("streamTitleText", "streamTitle"), ("streamTitleGreen", "streamTitle"),
         ("streamTitleOrange", "streamTitle"),
         # 字压在渐变上时查最不利的一头：白字查亮的，彩字查暗的
         ("onAccent", "accentTop"), ("onAccent", "accentBottom"), ("onAccent", "stopTop"), ("streamText", "glassTop"), ("text2", "surfaceTop"), ("green", "surfaceTop"), ("streamRed", "glassBottom"),  # 红字只有菜单最后一行「断开」
         ("streamTitleGreen", "streamGrooveBottom"), ("streamTitleOrange", "streamGrooveBottom")]
AA = 4.5


def parse(c: str) -> tuple[float, float, float, float]:
    c = c.strip()
    if c.startswith("#"):
        h = c[1:]
        if len(h) == 3:
            h = "".join(x * 2 for x in h)
        return int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), (int(h[6:8], 16) / 255 if len(h) == 8 else 1.0)
    m = re.match(r"rgba?\(([^)]+)\)", c)
    if not m:
        raise ValueError(f"认不出的颜色 {c}")
    parts = [float(x) for x in m.group(1).split(",")]
    return parts[0], parts[1], parts[2], parts[3] if len(parts) > 3 else 1.0


def over(fg, bg):
    a = fg[3]
    return tuple(fg[i] * a + bg[i] * (1 - a) for i in range(3)) + (1.0,)


def lum(c):
    def ch(v):
        v /= 255
        return v / 12.92 if v <= 0.03928 else ((v + 0.055) / 1.055) ** 2.4
    r, g, b = (ch(x) for x in c[:3])
    return 0.2126 * r + 0.7152 * g + 0.0722 * b


def ratio(a, b):
    la, lb = sorted((lum(a), lum(b)), reverse=True)
    return (la + 0.05) / (lb + 0.05)


def check(root: Path) -> list[str]:
    path = root / TOKENS
    if not path.exists():
        return [f"{TOKENS} 不存在"]
    colors = json.loads(path.read_text(encoding="utf-8"))["color"]
    out = []
    for mode, pal in colors.items():
        base = parse(pal.get("card", "#FFFFFF" if mode == "light" else "#1E1E1E"))
        base = over(base, (255, 255, 255, 1) if mode == "light" else (0, 0, 0, 1))
        for fg_key, bg_key in PAIRS:
            if fg_key not in pal:
                out.append(f"{TOKENS} {mode}.{fg_key} 缺失")
                continue
            bg = over(parse(pal[bg_key]), base) if bg_key else base
            r = ratio(over(parse(pal[fg_key]), bg), bg)
            if r < AA:
                out.append(f"{TOKENS} {mode}.{fg_key} 在 {bg_key or 'card'} 上对比度 {r:.2f} < {AA}")
    return out


if __name__ == "__main__":
    sys.exit(run(check))
