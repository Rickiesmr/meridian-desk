"""构建时写进程序的版本信息（R-014、R-015，K-12）：python tools/build/stamp.py [--ldflags]

- 版本号：仓库根目录的 VERSION（主.次.修订）。发布时改它、打 v 标签（docs/standards/git-release.md）。
- 提交哈希：git rev-parse --short=12 HEAD。“关于”页显示它；按 README 从源码编出来的程序和发布包一致（T-R015-2）。
  工作区有没提交的改动时也照样写这个哈希，不加 -dirty：发布构建在 CI 的干净检出上编，不会有这种情况，
  开发时加了后缀反而让“关于”页的格式和发布包不一样。
- 发布证书公钥：packaging/release-key.pub（PKIX DER 的 base64，一行）。还没生成发布证书时没有这个文件，
  编出来的程序不检查更新（update.ErrDisabled）。私钥不进仓库（D-09）。
- 发布仓库的只读令牌：环境变量 MERIDIANDESK_UPDATE_TOKEN（R-028，2026-12-11 用户定发布仓库私有、只让软件读）。
  用户本人在 GitHub 建的 fine-grained 令牌，只给 Rickiesmr/meridian-desk-releases 的 Contents 只读；不进仓库、不写日志。
  没设时编出来的程序不检查更新（同没有公钥）。

组网服务的 -ldflags 由 go_ldflags() 给：Win 打包脚本（package_win.py）和验收测试构建（tests/acceptance/live.py）都用它，
测试里“关于”页看到的版本号、提交哈希和发布包的来源相同。
"""
from __future__ import annotations

import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]


def version() -> str:
    return (ROOT / "VERSION").read_text(encoding="utf-8").strip()


def commit() -> str:
    r = subprocess.run(["git", "rev-parse", "--short=12", "HEAD"], cwd=ROOT, capture_output=True, text=True, check=True)
    return r.stdout.strip()


def release_key() -> str:
    f = ROOT / "packaging" / "release-key.pub"
    return f.read_text(encoding="utf-8").strip() if f.exists() else ""


TOKEN_FORMAT = re.compile(r"(github_pat|ghp)_[A-Za-z0-9_]+")


def update_token() -> str:
    """发布仓库令牌：去掉首尾空白和 BOM，格式不对就停下，不把用不了的令牌编进去。
    2026-12-12：从 Win 的 PowerShell 用管道经 SSH 把令牌传给 Mac 打包，PowerShell 在前面加了 UTF-8 BOM，
    Mac 0.1.35、0.1.36 编进的是“BOM + 令牌”，GitHub 一律回 401，这两个版本在设置里查不了更新。出错时不打印令牌。"""
    tok = os.environ.get("MERIDIANDESK_UPDATE_TOKEN", "").strip().lstrip("\ufeff").strip()
    if tok and not TOKEN_FORMAT.fullmatch(tok):
        raise SystemExit(f"MERIDIANDESK_UPDATE_TOKEN 格式不对（长度 {len(tok)}，开头不是 github_pat_ 或 ghp_，或带了别的字符）：检查传令牌的方式")
    return tok


def go_ldflags(extra: dict[str, str] | None = None) -> str:
    """组网服务入口（cmd/meridiandesk-svc/main.go）的 -X 参数。extra 覆盖或追加（如测试构建不需要发布证书公钥）。"""
    vals = {"version": version(), "commit": commit(), "releaseKey": release_key(),
            "updateToken": update_token()}
    vals.update(extra or {})
    return " ".join(f"-X main.{k}={v}" for k, v in vals.items() if v)


if __name__ == "__main__":
    print(go_ldflags() if "--ldflags" in sys.argv else f"{version()} {commit()}")
