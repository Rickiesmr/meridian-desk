"""发一个版本给已装好的电脑（R-028）：写更新清单、签名、传到私有发布仓库，传完从 GitHub 读回来核对。

由开发者本人在自己电脑上运行：签名要输发布证书私钥的密码（release_key.py sign 提示输入，不经过 AI）。

  python tools/release/publish.py --notes "一句话更新说明。" [--version 0.1.7] [--msi 路径] [--pkg 路径] [--dry-run]

做的事：
  1. 版本号默认取仓库根目录 VERSION，Win 安装包默认 dist/Meridian-Desk-<版本>-win-x64.msi，要已用发布证书签过（打包时设了
     MERIDIANDESK_SIGN_THUMBPRINT）；Mac 的 pkg 有就一起发，它旁边的同名 .dmg（安装盘）也一起传，不进清单。
     另传两份不带版本号的副本（STABLE_NAMES）：README 的下载链接 releases/latest/download/<名字> 永远指向最新版，
     Windows 点一个下 .msi、Mac 点一个下 .dmg（2026-12-14 用户：“这里要支持分开下载，dmg 和 msi”）。
  2. 发布仓库必须是私有的（2026-12-11 用户定：不公开给别人，只让软件用编进去的只读令牌读），而且还没有这个版本的发布。
  3. 在 dist/release-<版本>/ 写 update.json（版本、说明、每个安装包的文件名、大小、SHA-256），调 release_key.py sign 签名。
  4. 不加 --dry-run 时用 gh 建发布 v<版本>、标成“最新”，传安装包、update.json、update.json.sig；
     传完按组网服务的读法（GitHub API 的“最新发布”）读回来：标签对、三样文件都在、update.json 和本地逐字节一样。

清单里的 url 只用来认文件名：发布仓库是私有的，组网服务按文件名到“最新发布”的文件表里找下载地址（src/svc/update/github.go）。
"""
from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import release_key  # noqa: E402  同目录的签名脚本

ROOT = Path(__file__).resolve().parents[2]
DIST = ROOT / "dist"
# 和组网服务的 updateURL 指向同一个仓库（src/svc/cmd/meridiandesk-svc/main.go）
REPO = "Rickiesmr/meridian-desk-releases"


def run(cmd: list[str], **kw) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, check=True, text=True, encoding="utf-8", **kw)


def file_entry(repo: str, tag: str, path: Path) -> dict:
    """清单里一个安装包：文件名放在 url 里（只认最后一段），大小和 SHA-256 由组网服务下载后核对。"""
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return {"url": f"https://github.com/{repo}/releases/download/{tag}/{path.name}", "size": path.stat().st_size,
            "sha256": h.hexdigest()}


def build_manifest(version: str, notes: str, files: dict[str, dict]) -> bytes:
    """update.json 原文。签名对的是这些字节，签完不能再改（docs/system/runbook.md）。"""
    body = {"version": version, "notes": notes, "files": files}
    return (json.dumps(body, ensure_ascii=False, indent=2) + "\n").encode("utf-8")


def signed(path: Path) -> bool:
    """Windows 上看安装包有没有 Authenticode 签名（自签名的发布证书在别的电脑上不受信任，这里只看签了没有）。"""
    if sys.platform != "win32":
        return True
    ps = f"(Get-AuthenticodeSignature -LiteralPath '{path}').SignerCertificate -ne $null"
    out = run(["powershell", "-NoProfile", "-Command", ps], capture_output=True).stdout.strip()
    return out == "True"


def check_repo(repo: str, tag: str) -> None:
    vis = json.loads(run(["gh", "repo", "view", repo, "--json", "visibility"], capture_output=True).stdout)["visibility"]
    if vis != "PRIVATE":
        raise SystemExit(f"{repo} 现在是 {vis}：发布仓库要保持私有（用户 2026-12-11 定），先改回私有再发")
    r = subprocess.run(["gh", "release", "view", tag, "--repo", repo], capture_output=True, text=True, encoding="utf-8")
    if r.returncode == 0:
        raise SystemExit(f"{repo} 已经有 {tag} 的发布：版本号先加一（VERSION），别改已发出去的版本")


# 给第一次安装的人的固定下载名（README「下载」）：发布页上每个文件单独一个下载按钮，GitHub「软件包」页（ghcr.io）做不到
STABLE_NAMES = {".msi": "Meridian-Desk-win-x64.msi", ".dmg": "Meridian-Desk-mac-arm64.dmg"}


def stable_copies(out: Path, installers: list[Path]) -> list[Path]:
    """把 Win 的 .msi 和 Mac 的 .dmg 复制成不带版本号的名字放进 out，返回副本路径。"""
    copies = []
    for p in installers:
        name = STABLE_NAMES.get(p.suffix)
        if name:
            dst = out / name
            shutil.copyfile(p, dst)
            copies.append(dst)
    return copies


def verify_published(repo: str, tag: str, manifest: Path, names: list[str]) -> None:
    """按组网服务的读法读回“最新发布”：标签、文件表、update.json 原文都要对。"""
    latest = json.loads(run(["gh", "api", f"repos/{repo}/releases/latest"], capture_output=True).stdout)
    if latest.get("tag_name") != tag:
        raise SystemExit(f"“最新发布”是 {latest.get('tag_name')}，不是 {tag}：在 GitHub 上把 {tag} 设成 Latest")
    have = {a["name"] for a in latest.get("assets", [])}
    missing = [n for n in names if n not in have]
    if missing:
        raise SystemExit(f"发布里缺文件：{missing}")
    with tempfile.TemporaryDirectory() as d:
        run(["gh", "release", "download", tag, "--repo", repo, "--pattern", manifest.name, "--dir", d])
        if (Path(d) / manifest.name).read_bytes() != manifest.read_bytes():
            raise SystemExit("发布页上的 update.json 和本地签名的那份不一样：所有电脑都会拒绝这次更新，重新上传")


def main(argv: list[str] | None = None) -> None:
    ap = argparse.ArgumentParser(description="写更新清单、签名、发到私有发布仓库（R-028）")
    ap.add_argument("--notes", required=True, help="一句话更新说明，显示在“可以更新”的通知和设置页卡片上")
    ap.add_argument("--version", default=(ROOT / "VERSION").read_text(encoding="utf-8").strip())
    ap.add_argument("--msi", help="Win 安装包，默认 dist/Meridian-Desk-<版本>-win-x64.msi")
    ap.add_argument("--pkg", help="Mac 安装包（有就一起发）")
    ap.add_argument("--repo", default=REPO)
    ap.add_argument("--pfx", default=str(release_key.DEFAULT_DIR / release_key.PFX_NAME))
    ap.add_argument("--dry-run", action="store_true", help="只写清单和签名，不传")
    ap.add_argument("--pub", help=argparse.SUPPRESS)  # 只给测试：一次性测试钥匙的公钥
    args = ap.parse_args(argv)

    tag = f"v{args.version}"
    msi = Path(args.msi) if args.msi else DIST / f"Meridian-Desk-{args.version}-win-x64.msi"
    packages = {"win": msi}
    if args.pkg:
        packages["mac"] = Path(args.pkg)
    for p in packages.values():
        if not p.exists():
            raise SystemExit(f"没有 {p}：先打包")
        if p.suffix == ".msi" and not signed(p):
            raise SystemExit(f"{p.name} 没签名：打包前设 MERIDIANDESK_SIGN_THUMBPRINT（docs/system/runbook.md「打包」第 5 步）")
    if not args.notes.strip():
        raise SystemExit("更新说明不能为空")
    if not args.dry_run:
        check_repo(args.repo, tag)

    out = DIST / f"release-{args.version}"
    out.mkdir(parents=True, exist_ok=True)
    manifest = out / "update.json"
    manifest.write_bytes(build_manifest(args.version, args.notes.strip(),
                                        {k: file_entry(args.repo, tag, p) for k, p in packages.items()}))
    sign = ["sign", str(manifest), "--pfx", args.pfx] + (["--pub", args.pub] if args.pub else [])
    release_key.main(sign)  # 提示输入私钥密码；签完用公钥验一遍，验不过不写 .sig
    sig = manifest.with_name(manifest.name + ".sig")
    if args.dry_run:
        print(f"只演练：{manifest}、{sig} 已写好，没上传")
        return

    files = [str(p) for p in packages.values()] + [str(manifest), str(sig)]
    # Mac 的安装盘（tools/build/make_dmg.sh 在 .pkg 旁边打的同名 .dmg）一起传，给第一次下载安装的人；
    # 不进 update.json：软件内更新仍装 .pkg（src/svc/update/installer_darwin.go）
    if "mac" in packages and packages["mac"].with_suffix(".dmg").exists():
        files.append(str(packages["mac"].with_suffix(".dmg")))
    files += [str(p) for p in stable_copies(out, [Path(f) for f in files])]
    run(["gh", "release", "create", tag, "--repo", args.repo, "--title", f"Meridian Desk {args.version}",
         "--notes", args.notes.strip(), "--latest", *files])
    verify_published(args.repo, tag, manifest, [Path(f).name for f in files])
    print(f"已发布 {tag}：装好的电脑一天内查到，主人在本机设置点「更新」（或在设置页打开时马上看到）")


if __name__ == "__main__":
    if shutil.which("gh") is None:
        raise SystemExit("要 GitHub CLI（gh）并已登录：winget install GitHub.cli，然后 gh auth login")
    main()
