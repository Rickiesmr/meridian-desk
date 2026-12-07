"""监听地址检查（docs/standards/backend.md）：设备间协议和推流进程只在组网地址上监听，不监听所有网卡。

扫描我们自己的 Go / C++ 代码里的 Listen / bind 调用，凡是写死 0.0.0.0、::、空主机（":端口"）的都报。
真正的监听地址应来自组网模块给出的本机 100.x / fd7a: 地址。
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from _common import iter_files, rel, run  # noqa: E402

BAD = [
    re.compile(r'Listen\w*\([^)]*"(0\.0\.0\.0|\[::\]|::)?:\d+"'),   # Go: net.Listen("tcp", ":47989")
    re.compile(r'Listen\w*\([^)]*"0\.0\.0\.0'),
    re.compile(r"INADDR_ANY|in6addr_any"),                           # C/C++ 绑定所有网卡
    re.compile(r'address::from_string\("0\.0\.0\.0"\)|make_address\("0\.0\.0\.0"\)'),
]
ALLOW = "listen-ok:"  # 确有必要时（如只在回环上的测试）在同一行写 listen-ok: 原因


def check(root: Path) -> list[str]:
    out = []
    for p in iter_files(root, "src", (".go", ".cpp", ".h", ".mm")):
        if p.name.endswith("_test.go"):
            continue
        for i, line in enumerate(p.read_text(encoding="utf-8", errors="replace").splitlines()):
            if ALLOW in line:
                continue
            if any(r.search(line) for r in BAD):
                out.append(f"{rel(root, p)}:{i + 1} 监听了所有网卡，应只监听组网地址")
    return out


if __name__ == "__main__":
    sys.exit(run(check))
