"""用编好的推流进程核对两处补丁（先跑 tools/build/sunshine.sh）：

1. 本进程正占着桌面复制时，屏幕清单照样列得全（R-044，补丁 list-own-capture）。原来一块都列不出：控制端一连上，
   显示器面板整次会话都是空的，缩放也调不了。
2. 改码率要重建编码器时，开流握手里要说出来（R-045，补丁 live-bitrate）：控制端据此少改几次。
   自动挑（有 NVIDIA 显卡时是 NVENC，能在线改）和指定软件编码（要重建）各走一遍真的探测和 RTSP。

编 sunshine_live_test.cpp，和 build/sunshine 里编好的目标文件链在一起，跑的就是要发布的那份代码。
真屏幕要亮着、没锁。用法（仓库根目录）：python -X utf8 src/host/test/sunshine_live_test.py
"""
from __future__ import annotations

import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "tools" / "dev"))
import nvenc_rate_test as objects  # noqa: E402

LIVE, REBUILD = 0x40000000, 0x20000000  # 和 upstream/sunshine/src/live_bitrate.h 对上；控制端按这两个数认，不能改


def main() -> int:
    objects.CPP = Path(__file__).with_suffix(".cpp")
    work = Path(tempfile.mkdtemp(prefix="sunshine-live-"))
    failed = []

    def check(name: str, ok: bool, detail):
        print(("  通过  " if ok else "  失败  ") + f"{name}（{detail}）", flush=True)
        if not ok:
            failed.append(name)

    try:
        exe = objects.build(work)

        def run(*args: str) -> tuple[int, str, str]:
            log = work / f"{args[0]}{len(args)}{args[1] if len(args) > 1 else ''}.log"
            r = subprocess.run([str(exe), *args, str(log)], cwd=objects.BUILD, env=objects.ENV, capture_output=True, text=True,
                               encoding="utf-8", errors="replace", timeout=90)
            return r.returncode, r.stdout, log.read_text(encoding="utf-8", errors="replace")

        code, out, _ = run("displays")
        seen = {k: v.split() for k, v in re.findall(r"^(FREE|HELD)(.*)$", out, re.M)}
        if code == 3:
            print("  跳过  现在占不住桌面复制（锁屏、屏幕睡着、远程桌面）")
        else:
            check("占着桌面复制时屏幕清单和平时一样", bool(seen["FREE"]) and seen["HELD"] == seen["FREE"], seen)

        for port, want in ((49889, "auto"), (49789, "software")):
            code, out, log = run("flags", want, str(port))
            chosen = re.findall(r"Found H\.264 encoder: \S+ \[(\w+)\]", log)
            if code != 0 or not chosen:
                check(f"编码器 {want}：拿到了 DESCRIBE 的答复", False, f"退出码 {code}")
                continue
            flags = int(re.search(r"FLAGS (\d+)", out)[1])
            check(f"编码器 {want}：报了能改码率", bool(flags & LIVE), f"{flags:#x}")
            check(f"编码器 {want}：选中 {chosen[-1]}，{'不' if chosen[-1] == 'nvenc' else ''}要重建", bool(flags & REBUILD) == (chosen[-1] != "nvenc"), f"{flags:#x}")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("推流进程核对：" + ("失败 " + "、".join(failed) if failed else "通过"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
