"""日志敏感字段检查（docs/standards/backend.md）：日志里不记录组网密钥、证书私钥、剪贴板内容。

扫描 Go 的 slog / log 调用和 C++ 的 BOOST_LOG / logger 调用，键名或变量名带敏感词就报。
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from _common import iter_files, rel, run  # noqa: E402

LOG_CALL = re.compile(r"\b(log|logger|slog|BOOST_LOG\w*)\b[\w.]*\s*\(|BOOST_LOG\(|<<")
SENSITIVE = re.compile(
    r"(auth_?key|authkey|private_?key|privkey|node_?key|machine_?key|secret|password|passwd|token|clipboard|剪贴板)",
    re.I,
)


def check(root: Path) -> list[str]:
    out = []
    for p in iter_files(root, "src", (".go", ".cpp", ".h", ".mm")):
        if p.name.endswith("_test.go"):
            continue
        for i, line in enumerate(p.read_text(encoding="utf-8", errors="replace").splitlines()):
            code = line.split("//")[0]
            if LOG_CALL.search(code) and SENSITIVE.search(code):
                out.append(f"{rel(root, p)}:{i + 1} 日志调用里出现敏感字段：{SENSITIVE.search(code).group(0)}")
    return out


if __name__ == "__main__":
    sys.exit(run(check))
