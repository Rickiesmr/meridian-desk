"""从设计令牌生成主界面的 Theme.qml 单例（docs/standards/frontend.md「目录」、ui-design.md 04）。

令牌只有一份：docs/system/design-system/tokens.json。QML 里不写颜色、尺寸、时长字面量（tools/check/tokens.py 查），
都从 Theme.* 取；改风格只改 tokens.json 再跑本脚本。--check 只比对不写，CI 和 tools/test.py 用它发现“改了令牌忘了生成”。

用法：python tools/gen_theme.py [--check]
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOKENS = ROOT / "docs/system/design-system/tokens.json"
OUT = ROOT / "src/ui/Theme.qml"

RGBA = re.compile(r"rgba\(\s*(\d+)\s*,\s*(\d+)\s*,\s*(\d+)\s*,\s*([\d.]+)\s*\)")


def qml_color(v: str) -> str:
    """tokens.json 里的 #RRGGBB / rgba() 转成 QML 认的 #AARRGGBB。"""
    m = RGBA.fullmatch(v.strip())
    if m:
        r, g, b, a = int(m[1]), int(m[2]), int(m[3]), float(m[4])
        return f"#{round(a * 255):02X}{r:02X}{g:02X}{b:02X}"
    return v.upper()


def qml_name(key: str) -> str:
    """QML 把 on + 大写开头的名字当信号处理器（onAccent 读出来是空），这类令牌加 text 前缀：onAccent → textOnAccent。"""
    return "text" + cap(key) if re.match(r"on[A-Z]", key) else key


def cap(name: str) -> str:
    return name[:1].upper() + name[1:]


def qml_weight(w: int) -> str:
    """QML 的 font.weight 只认 100 的整数倍附近的枚举值，590 这类按最近的取。"""
    return str(min((100, 200, 300, 400, 500, 600, 700, 800, 900), key=lambda x: abs(x - w)))


def render(t: dict) -> str:
    light, dark = t["color"]["light"], t["color"]["dark"]
    lines = [
        "// 由 tools/gen_theme.py 从 docs/system/design-system/tokens.json 生成，不手改（docs/standards/frontend.md）。",
        "// 颜色默认跟随系统深浅色；字号是像素（tokens.json 按 macOS 的 pt 写，Qt 在两边都按逻辑像素画，视觉一致）。",
        "pragma Singleton",
        "import QtQuick",
        "",
        "QtObject {",
        "    /// 系统当前是深色模式",
        "    readonly property bool dark: Qt.styleHints.colorScheme === Qt.ColorScheme.Dark",
        "",
        "    // 颜色（只表示状态：绿直连、橙中继、红异常、蓝选中和主按钮）",
    ]
    for k in light:
        lines.append(f'    readonly property color {qml_name(k)}: dark ? "{qml_color(dark[k])}" : "{qml_color(light[k])}"')
    lines += ["", "    // 字体：Mac 用系统字体（SF + 苹方），Windows 用微软雅黑 UI（中英文都覆盖）。",
              "    // Mac 上不能写空字符串：2026-12-12 用户 Mac 上数字被拉得很宽、不整齐（“2 7 ·2 ·1”），在同一套 Qt 上实测",
              "    // font.family 为 \"\" 时 Qt 落到一种数字很宽的后备字体；取应用默认字体（.AppleSystemUIFont）就正常"]
    lines.append('    readonly property string fontFamily: Qt.platform.os === "osx" ? Qt.application.font.family : "Microsoft YaHei UI"')
    lines.append("    // 等宽：提交哈希、组网地址这类要逐字核对的（原型 .mono：SF Mono / Consolas）")
    lines.append('    readonly property string fontMono: Qt.platform.os === "osx" ? "Menlo" : "Consolas"')
    for k, v in t["fontSize"].items():
        lines.append(f"    readonly property real font{cap(k)}: {v}")
    for k, v in t["fontWeight"].items():
        lines.append(f"    readonly property int weight{cap(k)}: {qml_weight(v)}")
    lines += ["", "    // 间距、圆角、尺寸"]
    for k, v in t["spacing"].items():
        lines.append(f"    readonly property int space{k}: {v}")
    for k, v in t["radius"].items():
        lines.append(f"    readonly property int radius{cap(k)}: {v}")
    for k, v in t["size"].items():
        if isinstance(v, list):
            lines.append(f"    readonly property int size{cap(k)}Width: {v[0]}")
            lines.append(f"    readonly property int size{cap(k)}Height: {v[1]}")
        else:
            lines.append(f"    readonly property int size{cap(k)}: {v}")
    lines += ["", "    // 断点：窗口比它窄时收起（medium 以下侧栏只剩图标，wide 以下检查器变窄，原型 @media）"]
    for k, v in t["breakpoint"].items():
        lines.append(f"    readonly property int break{cap(k)}: {v}")
    lines += ["", "    // 动效时长（毫秒）和曲线（QML 的 Easing.BezierSpline 要 [x1, y1, x2, y2, 1, 1]）"]
    for k, v in t["motion"].items():
        if isinstance(v, int):
            lines.append(f"    readonly property int duration{cap(k)}: {v}")
    for k in ("spring", "ease"):
        nums = re.findall(r"[\d.]+", t["motion"][k])
        lines.append(f"    readonly property var {k}Curve: [{', '.join(nums)}, 1, 1]")
    lines.append("}")
    return "\n".join(lines) + "\n"


def main() -> int:
    text = render(json.loads(TOKENS.read_text(encoding="utf-8")))
    if "--check" in sys.argv:
        if not OUT.exists() or OUT.read_text(encoding="utf-8") != text:
            print("src/ui/Theme.qml 和 tokens.json 不一致：运行 python tools/gen_theme.py")
            return 1
        return 0
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(text, encoding="utf-8", newline="\n")
    print(f"已生成 {OUT.relative_to(ROOT).as_posix()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
