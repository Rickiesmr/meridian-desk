"""协议契约检查（docs/standards/api.md 第 25～27 行）：python tools/proto.py

依次：
  1. buf lint：规则见 src/protocol/buf.yaml（含每个消息、字段都要有注释）；
  2. buf format：格式和 buf 的标准格式一致；
  3. 生成的 Go 代码是最新的：按 buf.gen.yaml 重新生成到临时目录，和 src/svc/protocol/ 逐个文件比较；
  4. buf breaking：有发布标签（v*）时，和最新的发布标签比，不许删字段、改编号或类型；还没发布过就跳过。
要用的工具：buf、protoc-gen-go、protoc-gen-go-grpc（版本见 PROJECT_SNAPSHOT.md 第 2 节）。
"""
from __future__ import annotations

import filecmp
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PROTO = ROOT / "src/protocol"
GENERATED = ROOT / "src/svc/protocol"


def tool_path() -> str:
    """把 winget 和 go install 的安装目录加进 PATH：新装的工具在已打开的终端里可能还不在 PATH 上。"""
    extra = [Path.home() / "go/bin"]
    local = os.environ.get("LOCALAPPDATA")
    if local:
        extra += sorted((Path(local) / "Microsoft/WinGet/Packages").glob("bufbuild.buf_*/buf/bin"))
    return os.pathsep.join([os.environ.get("PATH", "")] + [str(p) for p in extra])


def run(cmd, cwd=PROTO, env=None) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True, encoding="utf-8")


def latest_release_tag() -> str | None:
    r = run(["git", "tag", "--list", "v*", "--sort=-v:refname"], cwd=ROOT)
    tags = r.stdout.split()
    return tags[0] if tags else None


def main() -> int:
    env = dict(os.environ, PATH=tool_path())
    buf = shutil.which("buf", path=env["PATH"])
    if not buf:
        print("找不到 buf，先安装（Windows：winget install bufbuild.buf；Mac：brew install bufbuild/buf/buf）")
        return 1
    failed = []

    r = run([buf, "lint"], env=env)
    print("lint：" + ("通过" if r.returncode == 0 else "不通过\n" + r.stdout + r.stderr))
    if r.returncode:
        failed.append("lint")

    r = run([buf, "format", "-d", "--exit-code"], env=env)
    print("格式：" + ("通过" if r.returncode == 0 else "不一致，在 src/protocol 下运行 buf format -w\n" + r.stdout))
    if r.returncode:
        failed.append("格式")

    with tempfile.TemporaryDirectory() as tmp:
        # 生成到临时目录再比较，不碰工作区。不能用 buf generate -o：它把 -o 拼在 out（../svc）前面，
        # 会写到临时目录的上一层。这里复制一份 buf.gen.yaml，把 out 换成临时目录，用 --template 指过去。
        gen = (PROTO / "buf.gen.yaml").read_text(encoding="utf-8")
        assert gen.count("out: ../svc") == 2, "buf.gen.yaml 的 out 改了，同步改这里"
        template = Path(tmp) / "buf.gen.yaml"
        template.write_text(gen.replace("out: ../svc", f"out: {Path(tmp).as_posix()}"), encoding="utf-8")
        r = run([buf, "generate", "--template", str(template)], env=env)
        if r.returncode:
            print("生成代码：失败\n" + r.stdout + r.stderr)
            failed.append("生成代码")
        else:
            fresh, stale = Path(tmp) / "protocol", []
            names = {p.relative_to(fresh) for p in fresh.rglob("*.go")} | {p.relative_to(GENERATED) for p in GENERATED.rglob("*.go")}
            for n in sorted(names):
                a, b = fresh / n, GENERATED / n
                if not (a.exists() and b.exists() and filecmp.cmp(a, b, shallow=False)):
                    stale.append(str(n))
            print("生成代码：" + ("最新" if not stale else "过期，在 src/protocol 下运行 buf generate：" + "、".join(stale)))
            if stale:
                failed.append("生成代码")

    tag = latest_release_tag()
    if tag is None:
        print("兼容：还没有发布标签，跳过 buf breaking")
    else:
        r = run([buf, "breaking", "--against", f"{ROOT.as_posix()}/.git#tag={tag},subdir=src/protocol"], env=env)
        print(f"兼容（对比 {tag}）：" + ("通过" if r.returncode == 0 else "不兼容\n" + r.stdout + r.stderr))
        if r.returncode:
            failed.append("兼容")

    print("协议契约检查" + ("全部通过" if not failed else "失败：" + "、".join(failed)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
