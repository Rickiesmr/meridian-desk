"""把软件图标打成各处要的格式（docs/system/design-system.md「软件图标」）。

大尺寸（40 像素起）用 Blender 渲染的大图，小尺寸（32 以下）用 src/ui/meridian.svg：同一个造型，线条加粗，缩小了才认得出。
产物都进仓库，打包脚本只管复制：packaging/win/meridian.ico、packaging/mac/meridian.icns、src/ui/art/logo.png。
只在改图标时跑，在 Windows 上跑（画矢量图借系统自带的 Edge，不用另装工具）：
  blender -b --factory-startup -P tools/art/render.py -- --out <文件夹> logo
  python tools/art/make_icon.py <文件夹>/logo.png
"""
from __future__ import annotations

import os
import struct
import subprocess
import sys
import tempfile
from io import BytesIO
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
SVG = ROOT / "src/ui/meridian.svg"
SMALL = 32  # 到这么大为止用矢量版
MAC_GRID = 824 / 1024  # Mac 图标网格：图形占画布的比例，四周留透明边，不然在程序坞里比别人大一圈


def vector(px: int) -> Image.Image:
    """用 Edge 把 SVG 画成 px 见方的透明底图片。"""
    edge = next(p for k in ("ProgramFiles(x86)", "ProgramFiles") if (p := Path(os.environ[k], "Microsoft/Edge/Application/msedge.exe")).exists())
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as d:
        page, out = Path(d, "p.html"), Path(d, "o.png")
        page.write_text(f"<style>*{{margin:0}}svg{{display:block;width:{px}px;height:{px}px}}</style>{SVG.read_text(encoding='utf-8')}", encoding="utf-8")
        subprocess.run([str(edge), "--headless", "--disable-gpu", f"--user-data-dir={d}/u", "--hide-scrollbars", "--force-device-scale-factor=1",
                        "--default-background-color=00000000", f"--window-size={px},{px}", f"--screenshot={out}", page.as_uri()],
                       check=True, capture_output=True, timeout=60)
        return Image.open(BytesIO(out.read_bytes())).convert("RGBA")


def main() -> int:
    if len(sys.argv) != 2:
        print(__doc__)
        return 2
    big, small = Image.open(sys.argv[1]).convert("RGBA"), vector(1024)

    def at(px: int, scale: float = 1.0) -> Image.Image:
        src, inner = small if px <= SMALL else big, round(px * scale)
        img, gap = Image.new("RGBA", (px, px)), (px - inner) // 2
        img.paste(src.resize((inner, inner), Image.LANCZOS), (gap, gap))
        return img

    def png(img: Image.Image) -> bytes:
        b = BytesIO()
        img.save(b, "PNG", optimize=True)
        return b.getvalue()

    sizes = (16, 20, 24, 32, 40, 48, 64, 128, 256)  # 20、40 是 125% 缩放下的通知区域和任务栏
    data = [png(at(s)) for s in sizes]
    head, pos = struct.pack("<HHH", 0, 1, len(sizes)), 6 + 16 * len(sizes)
    for s, d in zip(sizes, data):  # 每个尺寸各用各的图；Pillow 自己存 .ico 时只会拿一张来缩
        head += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(d), pos)
        pos += len(d)
    (ROOT / "packaging/win/meridian.ico").write_bytes(head + b"".join(data))

    kinds = (("icp4", 16), ("icp5", 32), ("ic11", 32), ("ic12", 64), ("ic07", 128), ("ic13", 256), ("ic08", 256), ("ic14", 512), ("ic09", 512), ("ic10", 1024))
    body = b"".join(k.encode() + struct.pack(">I", len(d) + 8) + d for k, d in ((k, png(at(s, MAC_GRID))) for k, s in kinds))
    (ROOT / "packaging/mac/meridian.icns").write_bytes(b"icns" + struct.pack(">I", len(body) + 8) + body)

    at(256).save(ROOT / "src/ui/art/logo.png", optimize=True)  # 界面里最大画到 60 多点，高分屏 200% 也够
    print("ico、icns、logo.png 都写好了")
    return 0


if __name__ == "__main__":
    sys.exit(main())
