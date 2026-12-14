# Mac 安装盘（DMG）窗口的背景图（需求 003 Mac 安装；2026-12-14 用户：“mac 能不能换成 dmg 安装包”，选“DMG 里放安装包”）。
# 窗口里只有一个安装包图标，背景告诉人做什么：双击它；第一次被系统拦下时去哪里点「仍要打开」（没有 Apple 开发者账号，
# 去不掉这一步，见 spec 003「待复核」）。安装包图标由访达画在 ICON_CENTER，图标下面的文件名也是访达画的，这里留出位置。
# 在 Mac 上跑（要苹方字体）：python3 background.py <标志 png> <输出目录>，产出 background.png（1x）和 background@2x.png，
# 由 tools/build/make_dmg.sh 用 tiffutil 合成一张多分辨率 tiff，视网膜屏和普通屏都清楚。
# 尺寸、坐标和 settings.py 的窗口、图标位置是一套，改一处要一起改。
import glob
import sys

from PIL import Image, ImageDraw, ImageFilter, ImageFont

W, H = 660, 420           # 窗口内容区，单位是点（1x 像素）
ICON_CENTER = (330, 196)  # 安装包图标中心，同 settings.py icon_locations
INK = (29, 29, 31)        # 正文：系统深色文字
MUTED = (110, 110, 115)   # 小字：系统次要文字
BRAND = (47, 125, 255)    # 标志渐变的中间色（src/ui/meridian.svg）


def font(size, weight):
    """苹方（中文）或旧金山（英文标题）。苹方在 macOS 新版本里是按需下载的资源，路径带哈希，所以按名字找。"""
    if weight == "title":
        path, index = "/System/Library/Fonts/SFNS.ttf", 0
    else:
        found = sorted(glob.glob("/System/Library/AssetsV2/com_apple_MobileAsset_Font*/*.asset/AssetData/PingFang.ttc"))
        if not found:
            found = ["/System/Library/Fonts/PingFang.ttc"]
        path = found[0]
        # 一个 .ttc 里有 HK、MO、TC、SC 各几种粗细，按名字挑简体那一个，不写死序号（27.2 上 SC 常规是第 3 个）
        want = ("PingFang SC", "Medium" if weight == "medium" else "Regular")
        index = 0
        for i in range(16):
            try:
                if ImageFont.truetype(path, size, index=i).getname() == want:
                    index = i
                    break
            except OSError:
                break
    f = ImageFont.truetype(path, size, index=index)
    if weight == "title":
        try:
            f.set_variation_by_name(b"Semibold")
        except Exception:  # 老系统的 SFNS 不是可变字体，用常规
            pass
    return f


def draw(scale, logo_path):
    s = scale
    img = Image.new("RGB", (W * s, H * s))
    # 很浅的竖向渐变，接近访达窗口本身的颜色，不抢图标
    top, bottom = (252, 253, 255), (239, 243, 249)
    px = img.load()
    for y in range(H * s):
        t = y / (H * s - 1)
        c = tuple(round(top[i] + (bottom[i] - top[i]) * t) for i in range(3))
        for x in range(W * s):
            px[x, y] = c
    # 图标后面一圈很淡的品牌蓝光晕，视线落到要双击的地方
    glow = Image.new("L", img.size, 0)
    r = 120 * s
    cx, cy = ICON_CENTER[0] * s, ICON_CENTER[1] * s
    ImageDraw.Draw(glow).ellipse((cx - r, cy - r, cx + r, cy + r), fill=46)
    glow = glow.filter(ImageFilter.GaussianBlur(48 * s))
    img = Image.composite(Image.new("RGB", img.size, BRAND), img, glow)

    d = ImageDraw.Draw(img)
    # 顶上：标志 + 名字，居中
    logo = Image.open(logo_path).convert("RGBA").resize((34 * s, 34 * s), Image.LANCZOS)
    title_font = font(22 * s, "title")
    title = "Meridian Desk"
    tw = d.textlength(title, font=title_font)
    gap = 10 * s
    x0 = (W * s - (logo.width + gap + tw)) / 2
    y_logo = 34 * s
    img.paste(logo, (round(x0), y_logo), logo)
    d.text((x0 + logo.width + gap, y_logo + logo.height / 2), title, font=title_font, fill=INK, anchor="lm")

    # 图标下方访达会写文件名（约到 290），说明从 312 开始
    d.text((W * s / 2, 318 * s), "双击上面的安装包，按提示装好", font=font(15 * s, "medium"), fill=INK, anchor="mm")
    small = font(12 * s, "regular")
    d.text((W * s / 2, 362 * s), "第一次打开如果系统提示无法验证开发者：", font=small, fill=MUTED, anchor="mm")
    d.text((W * s / 2, 382 * s), "前往「系统设置 › 隐私与安全性」，在下面点「仍要打开」", font=small, fill=MUTED, anchor="mm")
    return img


def main():
    logo, out = sys.argv[1], sys.argv[2].rstrip("/")
    draw(1, logo).save(f"{out}/background.png", dpi=(72, 72))
    draw(2, logo).save(f"{out}/background@2x.png", dpi=(144, 144))
    print("BACKGROUND_OK")


if __name__ == "__main__":
    main()
