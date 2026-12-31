"""QML 结构检查（docs/standards/frontend.md 05、component.md 09）。

- 目录和命名：src/ui/base/ 下组件以 Od 开头；src/ui/pages/ 下以 Page 结尾；文件名首字母大写；
- 基础组件不引用视图模型（名字以 Vm 结尾或 import meridiandesk.app 的对象）；
- QML 不直接发网络请求、不读写文件（XMLHttpRequest、FileIO、Qt.openUrlExternally 以外的文件 URL）；
- 业务组件不跨模块 import 另一个业务模块；
- 单个文件超过 200 行报警（Theme.qml 是 tools/gen_theme.py 生成的单例，拆不开，不算）；
- 写完的属性声明（值是 true、false、数字或行尾带注释）下一行以 `|`、`&&`、`+` 开头（续行）报错：这种续行会接到那个属性上，不是接到前面想续的表达式
  （0.1.28 把 Mac 属性插进防窥画面 flags 的两行之间，“鼠标穿透”被接走，开着防窥时鼠标全被挡住）。
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from _common import iter_files, rel, run  # noqa: E402

MAX_LINES = 200
FORBIDDEN = re.compile(r"\bXMLHttpRequest\b|\bFileIO\b|\bLocalStorage\b")
VIEWMODEL = re.compile(r"\b\w+Vm\b|^\s*import\s+meridiandesk\.app\b")
MODULE_IMPORT = re.compile(r'^\s*import\s+"\.\./(\w+)"')
# 已经写完的属性声明：值是 true、false、数字，或行尾带注释。多行字符串、多行算式这类本来就续写的不算
PROPERTY_DECL = re.compile(r"^\s*(readonly\s+)?property\s[^:]*:\s*(?:(?:true|false|-?[\d.]+)\s*(?://.*)?|.*//.*)$")
CONTINUATION = re.compile(r"^\s*(\||&&|\+)")


def check(root: Path) -> list[str]:
    out = []
    ui = root / "src/ui"
    for p in iter_files(root, "src/ui", (".qml",)):
        r = rel(root, p)
        parts = p.relative_to(ui).parts
        layer = parts[0] if len(parts) > 1 else ""
        text = p.read_text(encoding="utf-8", errors="replace")
        lines = text.splitlines()
        if not p.stem[:1].isupper():
            out.append(f"{r}:1 QML 文件名要大写开头（与组件名一致）")
        if layer == "base" and not p.stem.startswith("Od"):
            out.append(f"{r}:1 基础组件名要以 Od 开头")
        if layer == "pages" and not p.stem.endswith("Page"):
            out.append(f"{r}:1 页面名要以 Page 结尾")
        if len(lines) > MAX_LINES and p.name != "Theme.qml":
            out.append(f"{r}:1 有 {len(lines)} 行，超过 {MAX_LINES} 行要拆")
        for i, line in enumerate(lines):
            code = line.split("//")[0]
            if FORBIDDEN.search(code):
                out.append(f"{r}:{i + 1} QML 不直接发请求或读写文件，数据从 C++ 视图模型来")
            if layer == "base" and VIEWMODEL.search(code):
                out.append(f"{r}:{i + 1} 基础组件不能引用视图模型")
            if i > 0 and CONTINUATION.match(code) and PROPERTY_DECL.match(lines[i - 1]):
                out.append(f"{r}:{i + 1} 这行续接的是上一行的属性声明，多半是属性插进了别的表达式中间")
            m = MODULE_IMPORT.match(code)
            if m and layer not in ("pages",) and m.group(1) not in ("base", layer):
                out.append(f"{r}:{i + 1} 业务组件不跨模块引用 {m.group(1)}，共用的下沉到 base/")
    return out


if __name__ == "__main__":
    sys.exit(run(check))
