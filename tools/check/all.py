"""依次运行全部检查脚本，任何一项有违规就以非零退出（提交前检查和 CI 用）。"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
import comments, contrast, data_dict, deferrals, error_texts, listen_addr, log_secrets, qml_imports, tokens, upstream_patches  # noqa: E401,E402
from _common import ROOT  # noqa: E402

CHECKS = [comments, contrast, data_dict, deferrals, error_texts, listen_addr, log_secrets, qml_imports, tokens, upstream_patches]


def main(argv: list[str]) -> int:
    root = Path(argv[0]).resolve() if argv else ROOT
    bad = 0
    for mod in CHECKS:
        problems = mod.check(root)
        for p in problems:
            print(f"[{mod.__name__}] {p}")
        bad += len(problems)
        print(f"{mod.__name__}: {'通过' if not problems else f'{len(problems)} 处违规'}")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
