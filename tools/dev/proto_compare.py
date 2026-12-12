"""界面和原型并排对照（docs/standards/ui-design.md「和原型对照」，K-13 起每片有界面的切片收尾时用）。

用无头 Chrome 打开原型（藏掉演示开关、可选先执行一段 JS 切到某个状态），裁出原型窗口，
和真主界面的窗口截图（PrintWindow 截的，外框调成同样的物理像素）左右拼成一张。

  python tools/dev/proto_compare.py --real 截图.png --out evidence/k13-relay-vs-prototype.png \
      --js "[...document.querySelectorAll('#list .row')].find(r => /MacBook Pro（家）/.test(r.textContent)).click()"

--scale 要和本机显示缩放一致（150% 写 1.5），原型窗口 1180×720 才和真窗口同尺寸。
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
PROTO = ROOT / "specs/001-一体化远控/prototype/index.html"
VIEW = (1400, 900)            # 原型页面的视口：窗口 1180×720 居中
WINDOW = (110, 71, 1180, 720)  # 原型 .window 在这个视口里的位置和大小（CSS 像素）
CHROMES = [r"C:\Program Files\Google\Chrome\Application\chrome.exe",
           r"C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe",
           "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome"]


def render(js: str, scale: float, work: Path) -> Image.Image:
    """无头浏览器截原型，返回裁好的原型窗口。"""
    page = work / "proto.html"
    html = PROTO.read_text(encoding="utf-8").replace("</head>", "<style>.demo{display:none!important}</style></head>", 1)
    if js:
        html = html.replace("</body>", f"<script>setTimeout(() => {{ {js} }}, 300)</script></body>", 1)
    page.write_text(html, encoding="utf-8")
    chrome = next((c for c in CHROMES if Path(c).exists()), None) or shutil.which("chrome") or shutil.which("chromium")
    if not chrome:
        raise SystemExit("没找到 Chrome / Edge")
    shot = work / "proto.png"
    # 动画要跑完：虚拟时间给足 15 秒，不然截到半透明的过渡帧
    subprocess.run([chrome, "--headless=new", "--hide-scrollbars", f"--user-data-dir={work / 'profile'}",
                    f"--window-size={VIEW[0]},{VIEW[1]}", f"--force-device-scale-factor={scale}",
                    "--virtual-time-budget=15000", f"--screenshot={shot}", page.as_uri()],
                   check=True, capture_output=True)
    x, y, w, h = (round(v * scale) for v in WINDOW)
    return Image.open(shot).crop((x, y, x + w, y + h))


def side_by_side(proto: Image.Image, real: Image.Image, shrink: int) -> Image.Image:
    font = ImageFont.truetype("C:/Windows/Fonts/msyh.ttc", 36) if Path("C:/Windows/Fonts/msyh.ttc").exists() else None
    c = Image.new("RGB", (proto.width + real.width + 40, max(proto.height, real.height) + 70), "white")
    d = ImageDraw.Draw(c)
    d.text((10, 12), "原型 prototype/index.html", fill="black", font=font)
    d.text((proto.width + 50, 12), "真主界面", fill="black", font=font)
    c.paste(proto, (0, 70))
    c.paste(real, (proto.width + 40, 70))
    return c.resize((c.width // shrink, c.height // shrink), Image.LANCZOS) if shrink > 1 else c


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--real", required=True, help="真主界面的窗口截图（PrintWindow）")
    ap.add_argument("--out", required=True, help="拼好的图放哪")
    ap.add_argument("--js", default="", help="截图前在原型里执行的 JS（点某一行、切到本机设置…）")
    ap.add_argument("--scale", type=float, default=1.5, help="本机显示缩放（150%% 写 1.5）")
    ap.add_argument("--shrink", type=int, default=2, help="拼好后缩小几倍（证据图不用全尺寸）")
    a = ap.parse_args()
    with tempfile.TemporaryDirectory(prefix="meridiandesk-proto-") as work:
        out = side_by_side(render(a.js, a.scale, Path(work)), Image.open(a.real), a.shrink)
    out.save(a.out, optimize=True)
    print(f"已拼好 {a.out}（{out.width}×{out.height}）")


if __name__ == "__main__":
    main()
