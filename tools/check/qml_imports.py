"""QML 结构检查（docs/standards/frontend.md 05、component.md 09）。

- 目录和命名：src/ui/base/ 下组件以 Od 开头；src/ui/pages/ 下以 Page 结尾；文件名首字母大写；
- 基础组件不引用视图模型（名字以 Vm 结尾或 import meridiandesk.app 的对象）；
- QML 不直接发网络请求、不读写文件（XMLHttpRequest、FileIO、Qt.openUrlExternally 以外的文件 URL）；
- 业务组件不跨模块 import 另一个业务模块；
- 单个文件超过 200 行报警。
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
        if len(lines) > MAX_LINES:
            out.append(f"{r}:1 有 {len(lines)} 行，超过 {MAX_LINES} 行要拆")
        for i, line in enumerate(lines):
            code = line.split("//")[0]
            if FORBIDDEN.search(code):
                out.append(f"{r}:{i + 1} QML 不直接发请求或读写文件，数据从 C++ 视图模型来")
            if layer == "base" and VIEWMODEL.search(code):
                out.append(f"{r}:{i + 1} 基础组件不能引用视图模型")
            m = MODULE_IMPORT.match(code)
            if m and layer not in ("pages",) and m.group(1) not in ("base", layer):
                out.append(f"{r}:{i + 1} 业务组件不跨模块引用 {m.group(1)}，共用的下沉到 base/")
    return out


if __name__ == "__main__":
    sys.exit(run(check))
